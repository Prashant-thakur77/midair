/* MIDAIR far-end node (W5500-EVB-Pico, RP2040).
 *
 * ADC0..2 (GP26..28) sample Va, Vb, Vc round robin at 12 kHz, so each phase
 * at 4 kHz; fe_logic.c turns them into the present bits every half cycle; the
 * node publishes GOOSE VPRES (APPID 0x1000 + feeder*16 + node) every 4 ms and
 * at once on change, through the W5500 in MACRAW mode on SPI0.
 * Serial (UART0, 115200) commands: feeder N, node N, phases M, vnom MV,
 * zero, status. */
#include <stdio.h>
#include <string.h>

#include "fe_logic.h"
#include "goose.h"
#include "hardware/adc.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/spi.h"
#include "pico/stdlib.h"
#include "pico/unique_id.h"
#include "w5500.h"

#define PIN_MISO 16
#define PIN_CS 17
#define PIN_SCK 18
#define PIN_MOSI 19
#define PIN_RST 20
#define SPI_HZ (33u * 1000u * 1000u)

/* ADC counts -> mV: 3.3 V / 4096 per count through a 1:12 divider biased at 1.65 V */
static int32_t offset[3] = { 2048, 2048, 2048 };
static int32_t uv_per_count = 9668;

static uint8_t feeder = 1, node = 0;
static fe_cfg cfg = { 0x7, 8485, 600 };     /* the rig: about 12 V peak, 8.5 V RMS */
static fe_state fe;
static uint8_t mac[6];
static uint32_t stnum = 1, sqnum;
static uint32_t sent, send_fail, overruns;

/* samples from the ADC interrupt to the main loop */
#define QN 64u
static volatile uint16_t q[QN][3];
static volatile uint32_t qw, qr;

static void adc_irq(void)
{
    while (adc_fifo_get_level() >= 3) {
        uint16_t a = adc_fifo_get(), b = adc_fifo_get(), c = adc_fifo_get();
        uint32_t n = (qw + 1) % QN;
        if (n == qr) {
            overruns++;
            continue;
        }
        q[qw][0] = a & 0xFFF;
        q[qw][1] = b & 0xFFF;
        q[qw][2] = c & 0xFFF;
        qw = n;
    }
}

static void cs(int on)
{
    gpio_put(PIN_CS, on ? 0 : 1);
}

static void xfer(const uint8_t *tx, uint8_t *rx, size_t n)
{
    if (tx && rx)
        spi_write_read_blocking(spi0, tx, rx, n);
    else if (tx)
        spi_write_blocking(spi0, tx, n);
    else
        spi_read_blocking(spi0, 0, rx, n);
}

static void delay(unsigned ms)
{
    sleep_ms(ms);
}

static const w5500_io io = { cs, xfer };

static void send_vpres(bool changed)
{
    if (changed) {
        stnum++;
        sqnum = 0;
    }
    goose_frame g;
    memset(&g, 0, sizeof g);
    goose_mac((uint8_t)(0x10 + feeder), g.hdr.dst);
    memcpy(g.hdr.src, mac, 6);
    g.hdr.appid = GOOSE_APPID_VPRES(feeder, node);
    snprintf(g.gocbref, sizeof g.gocbref, "MIDAIRFarEnd%u_%u/LLN0$GO$gcbVpres", feeder, node);
    snprintf(g.datset, sizeof g.datset, "MIDAIRFarEnd%u_%u/LLN0$VPRES", feeder, node);
    snprintf(g.goid, sizeof g.goid, "VPRES");
    goose_utc_from_ns(time_us_64() * 1000u, g.t);   /* time since power-up: the node has no clock source */
    g.tal_ms = 20;
    g.stnum = stnum;
    g.sqnum = sqnum++;
    g.confrev = 1;
    ds_vpres v = { fe.present, { fe.rms_mv[0], fe.rms_mv[1], fe.rms_mv[2] } };
    ds_vpres_put(&g, &v);
    static uint8_t buf[512];
    int n = goose_encode(&g, buf, sizeof buf);
    if (n > 0 && w5500_send(&io, buf, (size_t)n) == 0)
        sent++;
    else
        send_fail++;
}

static char line[48];
static unsigned line_n;

static void status(void)
{
    printf("{\"feeder\":%u,\"node\":%u,\"phases\":%u,\"vnom_mv\":%ld,\"present\":%u,\"rms_mv\":[%ld,%ld,%ld],"
           "\"sent\":%lu,\"send_fail\":%lu,\"overruns\":%lu,\"link\":%d}\n",
           feeder, node, cfg.phases, (long)cfg.v_ln_nom_mv, fe.present, (long)fe.rms_mv[0], (long)fe.rms_mv[1],
           (long)fe.rms_mv[2], (unsigned long)sent, (unsigned long)send_fail, (unsigned long)overruns,
           w5500_link(&io));
}

static void command(const char *c, const uint16_t last[3])
{
    long a;
    if (sscanf(c, "feeder %ld", &a) == 1 && a >= 1 && a <= 8)
        feeder = (uint8_t)a;
    else if (sscanf(c, "node %ld", &a) == 1 && a >= 0 && a <= 3)
        node = (uint8_t)a;
    else if (sscanf(c, "phases %ld", &a) == 1 && a >= 1 && a <= 7)
        cfg.phases = (uint8_t)a;
    else if (sscanf(c, "vnom %ld", &a) == 1 && a > 0)
        cfg.v_ln_nom_mv = (int32_t)a;
    else if (strcmp(c, "zero") == 0)        /* with the inputs at 0 V */
        for (int p = 0; p < 3; p++)
            offset[p] = last[p];
    else if (strcmp(c, "status") != 0) {
        printf("{\"error\":\"unknown command\"}\n");
        return;
    }
    fe_init(&fe, &cfg);
    status();
}

int main(void)
{
    stdio_init_all();
    pico_unique_board_id_t id;
    pico_get_unique_board_id(&id);
    mac[0] = 0x02;
    mac[1] = 0x4D;
    memcpy(mac + 2, id.id + 4, 4);
    spi_init(spi0, SPI_HZ);
    gpio_set_function(PIN_MISO, GPIO_FUNC_SPI);
    gpio_set_function(PIN_SCK, GPIO_FUNC_SPI);
    gpio_set_function(PIN_MOSI, GPIO_FUNC_SPI);
    gpio_init(PIN_CS);
    gpio_set_dir(PIN_CS, GPIO_OUT);
    gpio_put(PIN_CS, 1);
    gpio_init(PIN_RST);
    gpio_set_dir(PIN_RST, GPIO_OUT);
    gpio_put(PIN_RST, 0);
    sleep_ms(2);
    gpio_put(PIN_RST, 1);
    sleep_ms(50);
    int r = w5500_init(&io, mac, delay);
    printf("{\"boot\":\"midair-farend\",\"w5500\":%d,\"mac\":\"%02x:%02x:%02x:%02x:%02x:%02x\"}\n", r, mac[0], mac[1],
           mac[2], mac[3], mac[4], mac[5]);
    fe_init(&fe, &cfg);

    adc_init();
    adc_gpio_init(26);
    adc_gpio_init(27);
    adc_gpio_init(28);
    adc_select_input(0);
    adc_set_round_robin(0x7);
    adc_fifo_setup(true, false, 3, false, false);
    adc_set_clkdiv(48000000.0f / 12000.0f - 1.0f);  /* 12 kHz conversions: 4 kHz per phase */
    irq_set_exclusive_handler(ADC_IRQ_FIFO, adc_irq);
    adc_irq_set_enabled(true);
    irq_set_enabled(ADC_IRQ_FIFO, true);
    adc_run(true);

    uint16_t last[3] = { 2048, 2048, 2048 };
    uint32_t drain = 0;
    for (;;) {
        while (qr != qw) {
            int32_t v[3];
            for (int p = 0; p < 3; p++) {
                last[p] = q[qr][p];
                v[p] = (int32_t)(((int64_t)((int32_t)last[p] - offset[p]) * uv_per_count) / 1000);
            }
            qr = (qr + 1) % QN;
            unsigned out = fe_sample(&fe, v);
            if (out & FE_SEND)
                send_vpres((out & FE_CHANGED) != 0);
            if (++drain >= 400) {           /* every 100 ms */
                drain = 0;
                w5500_drain(&io);
            }
        }
        int ch = getchar_timeout_us(0);
        if (ch >= 0) {
            if (ch == '\r' || ch == '\n') {
                line[line_n] = 0;
                if (line_n)
                    command(line, last);
                line_n = 0;
            } else if (line_n + 1 < sizeof line) {
                line[line_n++] = (char)ch;
            }
        }
    }
}
