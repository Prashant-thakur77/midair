/* MIDAIR station box (NUCLEO-H743ZI2): sine source, merging unit, breaker IED.
 *
 *  - TIM1: 20 kHz centre-aligned SPWM, 400-entry sine, 3 phases -> DRV8313
 *  - TIM2: 4 kHz TRGO -> ADC1 (4 currents) and ADC3 (3 voltages), DMA ping-pong
 *  - each sample: one IEC 61850-9-2LE SV frame (codec shared with the relay)
 *  - GOOSE TRIP / PROBE in, BKR out (retransmitted), breaker rules in st_logic.c
 *  - break wire and hardwired line on EXTI, time-stamped on a 1 MHz clock (TIM5)
 *  - timing record (break -> trip received -> contact open -> current zero)
 *    printed on the ST-LINK serial port, measured by this box, not the relay
 * The decisions live in st_logic.c (host-tested); this file is the glue. */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board.h"
#include "goose.h"
#include "st_logic.h"
#include "stm32h7xx_hal.h"
#include "sv.h"

#define PWM_ARR 5000u               /* 200 MHz / (2 x 5000) = 20 kHz */
#define SINE_N 400u                 /* 20 kHz / 400 = 50 Hz */
#define RXBUF_LEN 1536u
#define RXBUF_N (ETH_RX_DESC_CNT + 4u)

/* ---------------------------------------------------------------- state */
static ETH_HandleTypeDef heth;
static ETH_TxPacketConfigTypeDef txcfg;
static ETH_DMADescTypeDef rx_desc[ETH_RX_DESC_CNT] __attribute__((aligned(32)));
static ETH_DMADescTypeDef tx_desc[ETH_TX_DESC_CNT] __attribute__((aligned(32)));
static uint8_t rx_pool[RXBUF_N][RXBUF_LEN] __attribute__((aligned(32)));
static volatile uint8_t rx_used[RXBUF_N];
static uint8_t tx_buf[SV_FRAME_MAX] __attribute__((aligned(32)));
static uint16_t rx_len;
static uint8_t mac[6];

static ADC_HandleTypeDef hadc1, hadc3;
static DMA_HandleTypeDef hdma1, hdma3;
static TIM_HandleTypeDef htim1, htim2, htim5;
static UART_HandleTypeDef huart3;
static volatile uint16_t adc1_buf[2 * ADC1_NCH] __attribute__((aligned(32)));
static volatile uint16_t adc3_buf[2 * ADC3_NCH] __attribute__((aligned(32)));
static volatile int sample_half = -1;       /* which half of the DMA buffers is fresh */
static volatile uint32_t sample_overruns;

static int16_t sine[SINE_N];
static volatile uint32_t pwm_phase, pwm_step = 1u << 16;   /* Q16 index into sine[] */
static volatile int32_t pwm_amp_milli = 800;

/* EXTI events, time-stamped in the ISR, handled in the main loop */
#define EV_N 32u
static volatile struct { uint64_t t; uint8_t kind, level; } ev_q[EV_N];
static volatile uint32_t ev_w, ev_r;
static volatile uint32_t tim5_hi;
static uint32_t tim5_last;

static st_state st;
static st_cfg cfg = { .feeder = 1, .fire_season = false, .hw_line_wired = true, .probe_ms = 200, .i_zero_ma = 30 };
static goose_retx bkr_retx;
static uint32_t smpcnt;
static uint64_t sv_sent, sv_fail, goose_rx, goose_bad;

/* calibration: value = (counts - offset) * gain_q16 >> 16, in mA (currents) or 10 mV (voltages)
 * Defaults: INA240A2 (50 V/V) on 50 mOhm around 1.65 V -> 0.3223 mA/count;
 * 1:12 divider around 1.65 V -> 9.67 mV/count = 0.967 x 10 mV. */
static struct { int32_t offset, gain_q16; } cal[7] = {
    { 2048, 21123 }, { 2048, 21123 }, { 2048, 21123 }, { 2048, 21123 },
    { 2048, 63373 }, { 2048, 63373 }, { 2048, 63373 },
};

/* ------------------------------------------------------------ clock, time */
static void clock_config(void)
{
    RCC_OscInitTypeDef o = { 0 };
    RCC_ClkInitTypeDef c = { 0 };
    HAL_PWREx_ConfigSupply(PWR_LDO_SUPPLY);
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);
    while (!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) {
    }
    o.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    o.HSEState = RCC_HSE_BYPASS;
    o.PLL.PLLState = RCC_PLL_ON;
    o.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    o.PLL.PLLM = 4;                 /* 2 MHz */
    o.PLL.PLLN = 400;               /* 800 MHz VCO */
    o.PLL.PLLP = 2;                 /* 400 MHz */
    o.PLL.PLLQ = 4;
    o.PLL.PLLR = 2;
    o.PLL.PLLRGE = RCC_PLL1VCIRANGE_1;
    o.PLL.PLLVCOSEL = RCC_PLL1VCOWIDE;
    o.PLL.PLLFRACN = 0;
    if (HAL_RCC_OscConfig(&o) != HAL_OK)
        for (;;) {
        }
    c.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2 |
                  RCC_CLOCKTYPE_D3PCLK1 | RCC_CLOCKTYPE_D1PCLK1;
    c.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    c.SYSCLKDivider = RCC_SYSCLK_DIV1;
    c.AHBCLKDivider = RCC_HCLK_DIV2;        /* 200 MHz */
    c.APB3CLKDivider = RCC_APB3_DIV2;
    c.APB1CLKDivider = RCC_APB1_DIV2;       /* 100 MHz, timers 200 MHz */
    c.APB2CLKDivider = RCC_APB2_DIV2;
    c.APB4CLKDivider = RCC_APB4_DIV2;
    if (HAL_RCC_ClockConfig(&c, FLASH_LATENCY_4) != HAL_OK)
        for (;;) {
        }
    RCC_PeriphCLKInitTypeDef p = { 0 };
    p.PeriphClockSelection = RCC_PERIPHCLK_ADC;
    p.AdcClockSelection = RCC_ADCCLKSOURCE_CLKP;    /* per_ck = HSI 64 MHz */
    HAL_RCCEx_PeriphCLKConfig(&p);
}

/* 64-bit microseconds from the free-running 32-bit TIM5 at 1 MHz. */
static uint64_t now_us(void)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    uint32_t lo = TIM5->CNT;
    if (lo < tim5_last)
        tim5_hi++;
    tim5_last = lo;
    uint64_t t = ((uint64_t)tim5_hi << 32) | lo;
    __set_PRIMASK(primask);
    return t;
}

/* ------------------------------------------------------------------ UART */
static char tx_ring[2048];
static volatile uint32_t tx_w, tx_r;

static void uart_puts(const char *s)
{
    while (*s) {
        uint32_t n = (tx_w + 1) % sizeof tx_ring;
        if (n == tx_r)
            return;                 /* full: drop the rest, never block the sample loop */
        tx_ring[tx_w] = *s++;
        tx_w = n;
    }
}

static void uart_pump(void)
{
    if (tx_r != tx_w && (USART3->ISR & USART_ISR_TXE_TXFNF)) {
        USART3->TDR = (uint8_t)tx_ring[tx_r];
        tx_r = (tx_r + 1) % sizeof tx_ring;
    }
}

static void logf_(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void logf_(const char *fmt, ...)
{
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    uart_puts(line);
}

/* ---------------------------------------------------------------- GPIO */
static void out(GPIO_TypeDef *port, uint16_t pin, int on)
{
    HAL_GPIO_WritePin(port, pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static void apply_outputs(void)
{
    /* order: open contacts before the source goes off, source on before a contact closes */
    if (!st.closed)
        out(RELAY_MAIN_PORT, RELAY_MAIN_PIN, 0);
    if (!st.probing)
        out(RELAY_PROBE_PORT, RELAY_PROBE_PIN, 0);
    int drv = st_driver_enable(&st);
    out(DRV_NSLEEP_PORT, DRV_NSLEEP_PIN, drv);
    out(DRV_EN_PORT, DRV_EN_PIN, drv);
    if (st.closed)
        out(RELAY_MAIN_PORT, RELAY_MAIN_PIN, 1);
    if (st.probing)
        out(RELAY_PROBE_PORT, RELAY_PROBE_PIN, 1);
    out(LED_GREEN_PORT, LED_GREEN_PIN, st.closed);
    out(LED_RED_PORT, LED_RED_PIN, !st.closed);
    out(LED_YELLOW_PORT, LED_YELLOW_PIN, st.alarms != 0);
}

static void gpio_init(void)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_GPIOF_CLK_ENABLE();
    __HAL_RCC_GPIOG_CLK_ENABLE();
    GPIO_InitTypeDef g = { 0 };
    /* outputs, all off (open, source off) before anything else */
    g.Mode = GPIO_MODE_OUTPUT_PP;
    g.Pull = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_LOW;
    out(RELAY_MAIN_PORT, RELAY_MAIN_PIN, 0);
    out(RELAY_PROBE_PORT, RELAY_PROBE_PIN, 0);
    g.Pin = RELAY_MAIN_PIN | RELAY_PROBE_PIN;
    HAL_GPIO_Init(GPIOD, &g);
    out(DRV_NSLEEP_PORT, DRV_NSLEEP_PIN, 0);
    out(DRV_EN_PORT, DRV_EN_PIN, 0);
    g.Pin = DRV_NSLEEP_PIN | DRV_EN_PIN;
    HAL_GPIO_Init(GPIOF, &g);
    g.Pin = LED_GREEN_PIN | LED_RED_PIN;
    HAL_GPIO_Init(GPIOB, &g);
    g.Pin = LED_YELLOW_PIN;
    HAL_GPIO_Init(GPIOE, &g);
    /* EXTI inputs */
    g.Mode = GPIO_MODE_IT_RISING_FALLING;
    g.Pull = GPIO_PULLUP;
    g.Pin = HWLINE_PIN;
    HAL_GPIO_Init(HWLINE_PORT, &g);
    g.Mode = GPIO_MODE_IT_RISING;
    g.Pin = BREAK_PIN;
    HAL_GPIO_Init(BREAK_PORT, &g);
    HAL_NVIC_SetPriority(EXTI15_10_IRQn, 1, 0);
    HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);
    /* analog inputs */
    g.Mode = GPIO_MODE_ANALOG;
    g.Pull = GPIO_NOPULL;
    g.Pin = GPIO_PIN_3 | GPIO_PIN_6;
    HAL_GPIO_Init(GPIOA, &g);
    g.Pin = GPIO_PIN_1;
    HAL_GPIO_Init(GPIOB, &g);
    g.Pin = GPIO_PIN_0;
    HAL_GPIO_Init(GPIOC, &g);
    g.Pin = GPIO_PIN_3 | GPIO_PIN_5 | GPIO_PIN_10;
    HAL_GPIO_Init(GPIOF, &g);
}

void HAL_GPIO_EXTI_Callback(uint16_t pin)
{
    uint32_t n = (ev_w + 1) % EV_N;
    if (n == ev_r)
        return;
    ev_q[ev_w].t = now_us();
    ev_q[ev_w].kind = pin == HWLINE_PIN ? 0 : 1;
    ev_q[ev_w].level = (uint8_t)HAL_GPIO_ReadPin(pin == HWLINE_PIN ? HWLINE_PORT : BREAK_PORT, pin);
    ev_w = n;
}

void EXTI15_10_IRQHandler(void)
{
    HAL_GPIO_EXTI_IRQHandler(HWLINE_PIN);
    HAL_GPIO_EXTI_IRQHandler(BREAK_PIN);
}

/* ------------------------------------------------------------- timers */
static void timers_init(void)
{
    __HAL_RCC_TIM1_CLK_ENABLE();
    __HAL_RCC_TIM2_CLK_ENABLE();
    __HAL_RCC_TIM5_CLK_ENABLE();
    /* TIM5: 1 MHz free-running clock for time stamps */
    htim5.Instance = TIM5;
    htim5.Init.Prescaler = 199;
    htim5.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim5.Init.Period = 0xFFFFFFFFu;
    HAL_TIM_Base_Init(&htim5);
    HAL_TIM_Base_Start(&htim5);
    /* TIM2: 4 kHz update -> TRGO -> ADC1 and ADC3 */
    htim2.Instance = TIM2;
    htim2.Init.Prescaler = 0;
    htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim2.Init.Period = 49999;
    HAL_TIM_Base_Init(&htim2);
    TIM_MasterConfigTypeDef m = { 0 };
    m.MasterOutputTrigger = TIM_TRGO_UPDATE;
    m.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
    HAL_TIMEx_MasterConfigSynchronization(&htim2, &m);
    /* TIM1: SPWM */
    for (unsigned i = 0; i < SINE_N; i++)
        sine[i] = (int16_t)lrintf(32767.0f * sinf(2.0f * 3.14159265f * (float)i / (float)SINE_N));
    GPIO_InitTypeDef g = { 0 };
    g.Pin = PWM_PINS;
    g.Mode = GPIO_MODE_AF_PP;
    g.Speed = GPIO_SPEED_FREQ_HIGH;
    g.Alternate = GPIO_AF1_TIM1;
    HAL_GPIO_Init(PWM_PORT, &g);
    htim1.Instance = TIM1;
    htim1.Init.Prescaler = 0;
    htim1.Init.CounterMode = TIM_COUNTERMODE_CENTERALIGNED1;
    htim1.Init.Period = PWM_ARR;
    htim1.Init.RepetitionCounter = 1;       /* one update per PWM period */
    htim1.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
    HAL_TIM_PWM_Init(&htim1);
    TIM_OC_InitTypeDef oc = { 0 };
    oc.OCMode = TIM_OCMODE_PWM1;
    oc.Pulse = PWM_ARR / 2;
    oc.OCPolarity = TIM_OCPOLARITY_HIGH;
    HAL_TIM_PWM_ConfigChannel(&htim1, &oc, TIM_CHANNEL_1);
    HAL_TIM_PWM_ConfigChannel(&htim1, &oc, TIM_CHANNEL_2);
    HAL_TIM_PWM_ConfigChannel(&htim1, &oc, TIM_CHANNEL_3);
    HAL_NVIC_SetPriority(TIM1_UP_IRQn, 2, 0);
    HAL_NVIC_EnableIRQ(TIM1_UP_IRQn);
    HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_1);
    HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_2);
    HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_3);
    __HAL_TIM_ENABLE_IT(&htim1, TIM_IT_UPDATE);
}

void TIM1_UP_IRQHandler(void)
{
    __HAL_TIM_CLEAR_IT(&htim1, TIM_IT_UPDATE);
    const uint32_t wrap = SINE_N << 16, third = wrap / 3;
    uint32_t ph = pwm_phase + pwm_step;
    if (ph >= wrap)
        ph -= wrap;
    pwm_phase = ph;
    int32_t half = PWM_ARR / 2, amp = pwm_amp_milli;
    uint32_t pa = ph, pb = ph + wrap - third, pc = ph + third;
    if (pb >= wrap)
        pb -= wrap;
    if (pc >= wrap)
        pc -= wrap;
    TIM1->CCR1 = (uint32_t)(half + (int32_t)((int64_t)sine[pa >> 16] * amp * half / (32767 * 1000)));
    TIM1->CCR2 = (uint32_t)(half + (int32_t)((int64_t)sine[pb >> 16] * amp * half / (32767 * 1000)));
    TIM1->CCR3 = (uint32_t)(half + (int32_t)((int64_t)sine[pc >> 16] * amp * half / (32767 * 1000)));
}

/* ------------------------------------------------------------------ ADC */
static void adc_one(ADC_HandleTypeDef *h, ADC_TypeDef *inst, DMA_HandleTypeDef *d, DMA_Stream_TypeDef *stream,
                    uint32_t request, const uint32_t *ch, unsigned n)
{
    d->Instance = stream;
    d->Init.Request = request;
    d->Init.Direction = DMA_PERIPH_TO_MEMORY;
    d->Init.PeriphInc = DMA_PINC_DISABLE;
    d->Init.MemInc = DMA_MINC_ENABLE;
    d->Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
    d->Init.MemDataAlignment = DMA_MDATAALIGN_HALFWORD;
    d->Init.Mode = DMA_CIRCULAR;
    d->Init.Priority = DMA_PRIORITY_HIGH;
    d->Init.FIFOMode = DMA_FIFOMODE_DISABLE;
    HAL_DMA_Init(d);
    h->Instance = inst;
    h->Init.ClockPrescaler = ADC_CLOCK_ASYNC_DIV2;
    h->Init.Resolution = ADC_RESOLUTION_12B;
    h->Init.ScanConvMode = ADC_SCAN_ENABLE;
    h->Init.EOCSelection = ADC_EOC_SEQ_CONV;
    h->Init.LowPowerAutoWait = DISABLE;
    h->Init.ContinuousConvMode = DISABLE;
    h->Init.NbrOfConversion = n;
    h->Init.DiscontinuousConvMode = DISABLE;
    h->Init.ExternalTrigConv = ADC_EXTERNALTRIG_T2_TRGO;
    h->Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_RISING;
    h->Init.ConversionDataManagement = ADC_CONVERSIONDATA_DMA_CIRCULAR;
    h->Init.Overrun = ADC_OVR_DATA_OVERWRITTEN;
    h->Init.LeftBitShift = ADC_LEFTBITSHIFT_NONE;
    h->Init.OversamplingMode = DISABLE;
    HAL_ADC_Init(h);
    __HAL_LINKDMA(h, DMA_Handle, *d);
    static const uint32_t rank[4] = { ADC_REGULAR_RANK_1, ADC_REGULAR_RANK_2, ADC_REGULAR_RANK_3,
                                      ADC_REGULAR_RANK_4 };
    for (unsigned i = 0; i < n; i++) {
        ADC_ChannelConfTypeDef c = { 0 };
        c.Channel = ch[i];
        c.Rank = rank[i];
        c.SamplingTime = ADC_SAMPLETIME_16CYCLES_5;
        c.SingleDiff = ADC_SINGLE_ENDED;
        c.OffsetNumber = ADC_OFFSET_NONE;
        HAL_ADC_ConfigChannel(h, &c);
    }
    HAL_ADCEx_Calibration_Start(h, ADC_CALIB_OFFSET, ADC_SINGLE_ENDED);
}

static void adc_init(void)
{
    __HAL_RCC_ADC12_CLK_ENABLE();
    __HAL_RCC_ADC3_CLK_ENABLE();
    __HAL_RCC_DMA1_CLK_ENABLE();
    static const uint32_t ch1[ADC1_NCH] = { ADC_CHANNEL_15, ADC_CHANNEL_10, ADC_CHANNEL_5, ADC_CHANNEL_3 };
    static const uint32_t ch3[ADC3_NCH] = { ADC_CHANNEL_5, ADC_CHANNEL_4, ADC_CHANNEL_6 };
    adc_one(&hadc1, ADC1, &hdma1, DMA1_Stream0, DMA_REQUEST_ADC1, ch1, ADC1_NCH);
    adc_one(&hadc3, ADC3, &hdma3, DMA1_Stream1, DMA_REQUEST_ADC3, ch3, ADC3_NCH);
    HAL_NVIC_SetPriority(DMA1_Stream0_IRQn, 0, 0);
    HAL_NVIC_EnableIRQ(DMA1_Stream0_IRQn);
    HAL_ADC_Start_DMA(&hadc3, (uint32_t *)adc3_buf, 2 * ADC3_NCH);
    HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adc1_buf, 2 * ADC1_NCH);
}

void DMA1_Stream0_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma1);
}

/* ADC1 has the longer scan: when its half is done, ADC3's matching half is too. */
static void adc_half(int h)
{
    if (sample_half >= 0)
        sample_overruns++;
    sample_half = h;
}

void HAL_ADC_ConvHalfCpltCallback(ADC_HandleTypeDef *h)
{
    if (h == &hadc1)
        adc_half(0);
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *h)
{
    if (h == &hadc1)
        adc_half(1);
}

/* ------------------------------------------------------------- Ethernet */
void HAL_ETH_MspInit(ETH_HandleTypeDef *h)
{
    (void)h;
    __HAL_RCC_ETH1MAC_CLK_ENABLE();
    __HAL_RCC_ETH1TX_CLK_ENABLE();
    __HAL_RCC_ETH1RX_CLK_ENABLE();
    GPIO_InitTypeDef g = { 0 };
    g.Mode = GPIO_MODE_AF_PP;
    g.Pull = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    g.Alternate = GPIO_AF11_ETH;
    g.Pin = GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_7;      /* REF_CLK, MDIO, CRS_DV */
    HAL_GPIO_Init(GPIOA, &g);
    g.Pin = GPIO_PIN_1 | GPIO_PIN_4 | GPIO_PIN_5;      /* MDC, RXD0, RXD1 */
    HAL_GPIO_Init(GPIOC, &g);
    g.Pin = GPIO_PIN_11 | GPIO_PIN_13;                 /* TX_EN, TXD0 */
    HAL_GPIO_Init(GPIOG, &g);
    g.Pin = GPIO_PIN_13;                               /* TXD1 */
    HAL_GPIO_Init(GPIOB, &g);
}

void HAL_ETH_RxAllocateCallback(uint8_t **buff)
{
    *buff = NULL;
    for (unsigned i = 0; i < RXBUF_N; i++)
        if (!rx_used[i]) {
            rx_used[i] = 1;
            *buff = rx_pool[i];
            return;
        }
}

void HAL_ETH_RxLinkCallback(void **pStart, void **pEnd, uint8_t *buff, uint16_t Length)
{
    if (*pStart == NULL) {
        *pStart = buff;
        rx_len = 0;
    }
    *pEnd = buff;
    rx_len = (uint16_t)(rx_len + Length);
}

static void rx_free(const uint8_t *p)
{
    for (unsigned i = 0; i < RXBUF_N; i++)
        if (p == rx_pool[i])
            rx_used[i] = 0;
}

static int eth_init(void)
{
    /* a locally administered MAC from the chip's unique ID */
    uint32_t uid = HAL_GetUIDw0() ^ HAL_GetUIDw1() ^ HAL_GetUIDw2();
    mac[0] = 0x02;
    mac[1] = 0x4D;              /* 'M' */
    mac[2] = (uint8_t)(uid >> 24);
    mac[3] = (uint8_t)(uid >> 16);
    mac[4] = (uint8_t)(uid >> 8);
    mac[5] = (uint8_t)uid;
    heth.Instance = ETH;
    heth.Init.MACAddr = mac;
    heth.Init.MediaInterface = HAL_ETH_RMII_MODE;
    heth.Init.TxDesc = tx_desc;
    heth.Init.RxDesc = rx_desc;
    heth.Init.RxBuffLen = RXBUF_LEN;
    if (HAL_ETH_Init(&heth) != HAL_OK)
        return -1;
    memset(&txcfg, 0, sizeof txcfg);
    txcfg.Attributes = ETH_TX_PACKETS_FEATURES_CRCPAD;
    txcfg.ChecksumCtrl = ETH_CHECKSUM_DISABLE;
    txcfg.CRCPadCtrl = ETH_CRC_PAD_INSERT;
    ETH_MACFilterConfigTypeDef f;
    HAL_ETH_GetMACFilterConfig(&heth, &f);
    f.PassAllMulticast = ENABLE;        /* GOOSE goes to 01-0C-CD-01-00-xx */
    HAL_ETH_SetMACFilterConfig(&heth, &f);
    /* wait for the PHY link (up to 5 s), then match speed and duplex */
    uint32_t bsr = 0, t0 = HAL_GetTick();
    while (HAL_GetTick() - t0 < 5000) {
        HAL_ETH_ReadPHYRegister(&heth, PHY_ADDR, 1, &bsr);
        if (bsr & (1u << 2))
            break;
    }
    uint32_t scsr = 0;
    HAL_ETH_ReadPHYRegister(&heth, PHY_ADDR, 31, &scsr);    /* LAN8742A special control/status */
    ETH_MACConfigTypeDef mc;
    HAL_ETH_GetMACConfig(&heth, &mc);
    unsigned sp = (scsr >> 2) & 7u;
    mc.Speed = (sp & 2u) ? ETH_SPEED_100M : ETH_SPEED_10M;
    mc.DuplexMode = (sp & 4u) ? ETH_FULLDUPLEX_MODE : ETH_HALFDUPLEX_MODE;
    HAL_ETH_SetMACConfig(&heth, &mc);
    HAL_ETH_Start(&heth);
    return (bsr & (1u << 2)) ? 0 : 1;
}

static int eth_send(const uint8_t *frame, int n)
{
    if (n <= 0 || (size_t)n > sizeof tx_buf)
        return -1;
    memcpy(tx_buf, frame, (size_t)n);
    ETH_BufferTypeDef b = { tx_buf, (uint32_t)n, NULL };
    txcfg.Length = (uint32_t)n;
    txcfg.TxBuffer = &b;
    int r = HAL_ETH_Transmit(&heth, &txcfg, 2) == HAL_OK ? 0 : -1;
    HAL_ETH_ReleaseTxPacket(&heth);
    return r;
}

/* ------------------------------------------------------- frames out/in */
static sv_frame svf;
static uint8_t frame[SV_FRAME_MAX];

static void send_sv(int h)
{
    int32_t v[8];
    uint32_t q[8] = { 0, 0, 0, SV_Q_TEST, 0, 0, 0, SV_Q_TEST };
    const volatile uint16_t *a1 = &adc1_buf[h * ADC1_NCH], *a3 = &adc3_buf[h * ADC3_NCH];
    int32_t raw[7] = { a1[0], a1[1], a1[2], a1[3], a3[0], a3[1], a3[2] };
    int32_t val[7];
    for (int k = 0; k < 7; k++)
        val[k] = (int32_t)(((int64_t)(raw[k] - cal[k].offset) * cal[k].gain_q16) >> 16);
    v[0] = val[0];
    v[1] = val[1];
    v[2] = val[2];
    v[3] = val[3];                          /* ground truth: plate current, test quality */
    v[4] = val[4];
    v[5] = val[5];
    v[6] = val[6];
    v[7] = HAL_GPIO_ReadPin(BREAK_PORT, BREAK_PIN) == GPIO_PIN_SET ? 1 : 0;   /* ground truth: wire open */
    uint64_t t = now_us();
    st_on_current(&st, t, v);
    svf.asdu[0].smpcnt = (uint16_t)(smpcnt++ % 4000u);
    sv_pack_92le(&svf.asdu[0], v, q);
    int n = sv_encode(&svf, frame, sizeof frame);
    if (eth_send(frame, n) == 0)
        sv_sent++;
    else
        sv_fail++;
}

static void send_bkr(uint64_t t)
{
    goose_frame g;
    memset(&g, 0, sizeof g);
    goose_mac(0x02, g.hdr.dst);
    memcpy(g.hdr.src, mac, 6);
    g.hdr.appid = GOOSE_APPID_BKR;
    snprintf(g.gocbref, sizeof g.gocbref, "MIDAIRBreaker/LLN0$GO$gcbBkr");
    snprintf(g.datset, sizeof g.datset, "MIDAIRBreaker/LLN0$BKR");
    snprintf(g.goid, sizeof g.goid, "BKR");
    g.confrev = 1;
    ds_bkr b = { (uint8_t)(st.closed ? 1u << (cfg.feeder - 1) : 0u), true };
    ds_bkr_put(&g, &b);
    goose_retx_sent(&bkr_retx, &g, t * 1000u);
    int n = goose_encode(&g, frame, sizeof frame);
    eth_send(frame, n);
}

static goose_frame grx;

static void poll_rx(void)
{
    void *p = NULL;
    while (HAL_ETH_ReadData(&heth, &p) == HAL_OK && p) {
        uint64_t t = now_us();
        if (goose_decode((const uint8_t *)p, rx_len, &grx) == GOOSE_OK) {
            goose_rx++;
            if (grx.hdr.appid == GOOSE_APPID_TRIP) {
                ds_trip d;
                if (ds_trip_get(&grx, &d) == GOOSE_OK)
                    st_on_trip(&st, t, d.trip, d.close_permit, grx.tal_ms, grx.stnum);
            } else if (grx.hdr.appid == GOOSE_APPID_PROBE) {
                ds_probe d;
                if (ds_probe_get(&grx, &d) == GOOSE_OK)
                    st_on_probe(&st, t, d.probe);
            }
            apply_outputs();            /* a trip opens here, within the same pass */
        } else {
            goose_bad++;
        }
        rx_free((const uint8_t *)p);
        p = NULL;
    }
}

/* ------------------------------------------------------------- commands */
static char cmd[64];
static unsigned cmd_n;

static void status(void)
{
    logf_("{\"feeder\":%u,\"closed\":%d,\"probing\":%d,\"alarms\":%lu,\"hw\":%d,\"fire\":%d,\"amp\":%ld,"
          "\"sv_sent\":%lu,\"sv_fail\":%lu,\"goose_rx\":%lu,\"goose_bad\":%lu,\"overruns\":%lu,\"opens\":%lu,"
          "\"closes\":%lu}\r\n",
          cfg.feeder, st.closed, st.probing, (unsigned long)st.alarms, (int)st.hw, cfg.fire_season,
          (long)pwm_amp_milli, (unsigned long)sv_sent, (unsigned long)sv_fail, (unsigned long)goose_rx,
          (unsigned long)goose_bad, (unsigned long)sample_overruns, (unsigned long)st.opens,
          (unsigned long)st.closes);
}

static void command(const char *c)
{
    long a = 0, b = 0;
    if (sscanf(c, "amp %ld", &a) == 1 && a >= 0 && a <= 1000)
        pwm_amp_milli = (int32_t)a;
    else if (sscanf(c, "freq %ld", &a) == 1 && a >= 45000 && a <= 65000)     /* mHz */
        pwm_step = (uint32_t)((uint64_t)a * SINE_N * 65536u / 20000000u);
    else if (sscanf(c, "fire %ld", &a) == 1)
        cfg.fire_season = st.c.fire_season = a != 0;
    else if (sscanf(c, "hw %ld", &a) == 1)
        cfg.hw_line_wired = st.c.hw_line_wired = a != 0;
    else if (sscanf(c, "feeder %ld", &a) == 1 && a >= 1 && a <= 8) {
        cfg.feeder = (uint8_t)a;
        st_init(&st, &cfg, now_us());
    } else if (sscanf(c, "cal %ld %ld", &a, &b) == 2 && a >= 0 && a < 7)
        cal[a].gain_q16 = (int32_t)b;
    else if (sscanf(c, "zero %ld", &a) == 1 && a >= 0 && a < 7)
        cal[a].offset = a < ADC1_NCH ? adc1_buf[a] : adc3_buf[a - ADC1_NCH];  /* with nothing connected */
    else if (strcmp(c, "status") != 0) {
        logf_("{\"error\":\"unknown command\"}\r\n");
        return;
    }
    status();
}

static void poll_uart(void)
{
    while (USART3->ISR & USART_ISR_RXNE_RXFNE) {
        char ch = (char)USART3->RDR;
        if (ch == '\r' || ch == '\n') {
            cmd[cmd_n] = 0;
            if (cmd_n)
                command(cmd);
            cmd_n = 0;
        } else if (cmd_n + 1 < sizeof cmd) {
            cmd[cmd_n++] = ch;
        }
    }
    if (USART3->ISR & USART_ISR_ORE)
        USART3->ICR = USART_ICR_ORECF;
}

static void uart_init(void)
{
    __HAL_RCC_USART3_CLK_ENABLE();
    GPIO_InitTypeDef g = { 0 };
    g.Pin = GPIO_PIN_8 | GPIO_PIN_9;
    g.Mode = GPIO_MODE_AF_PP;
    g.Pull = GPIO_PULLUP;
    g.Speed = GPIO_SPEED_FREQ_LOW;
    g.Alternate = GPIO_AF7_USART3;
    HAL_GPIO_Init(GPIOD, &g);
    huart3.Instance = USART3;
    huart3.Init.BaudRate = 115200;
    huart3.Init.WordLength = UART_WORDLENGTH_8B;
    huart3.Init.StopBits = UART_STOPBITS_1;
    huart3.Init.Parity = UART_PARITY_NONE;
    huart3.Init.Mode = UART_MODE_TX_RX;
    huart3.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    huart3.Init.OverSampling = UART_OVERSAMPLING_16;
    HAL_UART_Init(&huart3);
}

/* newlib hooks: no files; stdout goes to the serial ring */
int _write(int fd, const char *p, int n);
int _read(int fd, char *p, int n);
int _close(int fd);
int _lseek(int fd, int off, int whence);
int _write(int fd, const char *p, int n)
{
    (void)fd;
    char b[64];
    for (int i = 0; i < n; i += (int)sizeof b - 1) {
        int k = n - i < (int)sizeof b - 1 ? n - i : (int)sizeof b - 1;
        memcpy(b, p + i, (size_t)k);
        b[k] = 0;
        uart_puts(b);
    }
    return n;
}
int _read(int fd, char *p, int n)
{
    (void)fd;
    (void)p;
    (void)n;
    return -1;
}
int _close(int fd)
{
    (void)fd;
    return -1;
}
int _lseek(int fd, int off, int whence)
{
    (void)fd;
    (void)off;
    (void)whence;
    return -1;
}

void SysTick_Handler(void)
{
    HAL_IncTick();
}

/* ----------------------------------------------------------------- main */
int main(void)
{
    SCB_EnableICache();         /* D-cache stays off: DMA buffers need no maintenance */
    HAL_Init();
    clock_config();
    gpio_init();                /* contacts open, source off */
    uart_init();
    uint64_t t = 0;
    timers_init();
    t = now_us();
    st_init(&st, &cfg, t);
    apply_outputs();
    int link = eth_init();
    logf_("{\"boot\":\"midair-station\",\"feeder\":%u,\"link\":%s,\"mac\":\"%02x:%02x:%02x:%02x:%02x:%02x\"}\r\n",
          cfg.feeder, link == 0 ? "\"up\"" : (link > 0 ? "\"down\"" : "\"init_failed\""), mac[0], mac[1], mac[2],
          mac[3], mac[4], mac[5]);
    memcpy(svf.hdr.src, mac, 6);
    sv_feeder_mac(cfg.feeder, svf.hdr.dst);
    svf.hdr.appid = (uint16_t)(SV_APPID_BASE + cfg.feeder);
    svf.n_asdu = 1;
    svf.asdu[0].confrev = 1;
    svf.asdu[0].smpsynch = 1;
    snprintf(svf.asdu[0].svid, sizeof svf.asdu[0].svid, "MIDAIR_F%u", cfg.feeder);
    goose_retx_init(&bkr_retx, 1000, t * 1000u);
    adc_init();
    HAL_TIM_Base_Start(&htim2);
    uint64_t next_ms = t;
    for (;;) {
        int h = sample_half;
        if (h >= 0) {
            sample_half = -1;
            send_sv(h);
        }
        poll_rx();
        while (ev_r != ev_w) {
            if (ev_q[ev_r].kind == 0)
                st_on_hwline(&st, ev_q[ev_r].t, ev_q[ev_r].level);
            else
                st_on_break(&st, ev_q[ev_r].t);
            ev_r = (ev_r + 1) % EV_N;
            apply_outputs();
        }
        t = now_us();
        if (t >= next_ms) {
            next_ms = t + 1000;
            st_tick(&st, t);
            apply_outputs();
            st_timing tm;
            if (st_take_timing(&st, &tm))
                logf_("{\"timing\":{\"break_to_trip_rx_us\":%lu,\"trip_rx_to_open_us\":%lu,"
                      "\"open_to_izero_us\":%lu,\"break_to_izero_us\":%lu,\"stnum\":%lu,\"reason\":%u}}\r\n",
                      (unsigned long)(tm.t_trip_rx_us ? tm.t_trip_rx_us - tm.t_break_us : 0),
                      (unsigned long)(tm.t_trip_rx_us && tm.t_open_us >= tm.t_trip_rx_us
                                          ? tm.t_open_us - tm.t_trip_rx_us : 0),
                      (unsigned long)(tm.t_izero_us - tm.t_open_us),
                      (unsigned long)(tm.t_izero_us - tm.t_break_us), (unsigned long)tm.trip_stnum,
                      tm.open_reason);
        }
        if (st.publish) {
            st.publish = false;
            goose_retx_change(&bkr_retx, t * 1000u);
        }
        if (goose_retx_due(&bkr_retx, t * 1000u))
            send_bkr(t);
        poll_uart();
        uart_pump();
    }
}
