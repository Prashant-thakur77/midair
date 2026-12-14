/* Firmware decision logic on the host: station box breaker rules and the
 * far-end presence node. */
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "check.h"
#include "fe_logic.h"
#include "gpio.h"
#include "st_logic.h"
#include "w5500.h"

#define MS 1000ull

/* Drive the hardwired line with a toggle pattern from t0 to t1 (us). */
static uint64_t hw_pattern(st_state *s, uint64_t t0, uint64_t t1, uint32_t half_us, int *level)
{
    uint64_t t = t0;
    for (; t + half_us <= t1; t += half_us) {
        *level ^= 1;
        st_on_hwline(s, t + half_us, *level);
        st_tick(s, t + half_us);
    }
    return t;
}

static void test_station(void)
{
    st_cfg c = { .feeder = 2, .fire_season = false, .hw_line_wired = false, .probe_ms = 200, .i_zero_ma = 50 };
    st_state s;
    uint64_t t = 1000 * MS;
    st_init(&s, &c, t);
    CHECK(!s.closed && (s.alarms & ST_AL_NEVER_HEARD) && s.publish);

    /* permit for another feeder only: stays open */
    st_on_trip(&s, t, 0x00, 0x01, 2010, 1);
    CHECK(!s.closed);
    /* trip bit set for us: stays open */
    st_on_trip(&s, t, 0x02, 0x00, 2010, 2);
    CHECK(!s.closed);
    /* close permit for us, no trip: closes, driver on */
    s.publish = false;
    st_on_trip(&s, t, 0x00, 0x02, 2010, 3);
    CHECK(s.closed && st_driver_enable(&s) && s.publish && s.closes == 1);

    /* break, then the trip arrives: opens at once, timing record measured on our clock */
    st_on_break(&s, t + 3 * MS);
    st_on_trip(&s, t + 40 * MS, 0x02, 0x00, 20, 4);
    CHECK(!s.closed && !st_driver_enable(&s) && s.opens == 1);
    int32_t i_hi[3] = { 900, -50, 10 }, i_lo[3] = { 10, -20, 49 };
    st_on_current(&s, t + 41 * MS, i_hi);
    st_timing tm;
    CHECK(!st_take_timing(&s, &tm));
    st_on_current(&s, t + 45 * MS, i_lo);
    CHECK(st_take_timing(&s, &tm));
    CHECK(tm.t_break_us == t + 3 * MS && tm.t_trip_rx_us == t + 40 * MS && tm.t_open_us == t + 40 * MS &&
          tm.t_izero_us == t + 45 * MS && tm.open_reason == ST_OPEN_GOOSE && tm.trip_stnum == 4);
    CHECK(!st_take_timing(&s, &tm));

    /* probe while open: probe contact 200 ms, driver on, main stays open */
    st_on_probe(&s, t + 100 * MS, 0x02);
    CHECK(s.probing && !s.closed && st_driver_enable(&s) && s.probes == 1);
    st_on_probe(&s, t + 150 * MS, 0x02);
    CHECK(s.probes == 1);
    /* a permit during the probe waits for the probe to end */
    st_on_trip(&s, t + 160 * MS, 0x00, 0x02, 2010, 5);
    CHECK(!s.closed);
    st_tick(&s, t + 300 * MS);
    CHECK(!s.probing && s.closed);
    /* a probe is never run on a closed feeder */
    st_on_probe(&s, t + 310 * MS, 0x02);
    CHECK(!s.probing && s.probes == 1);

    /* normal season: the TRIP dataset stops -> alarm, stays closed */
    t += 310 * MS;
    st_tick(&s, t + 2100 * MS);
    CHECK((s.alarms & ST_AL_GOOSE_LOST) && s.closed);
    /* and with the dataset lost, no new close is possible */
    st_on_trip(&s, t + 2200 * MS, 0x02, 0x00, 2010, 6);
    CHECK(!s.closed && !(s.alarms & ST_AL_GOOSE_LOST));
    st_tick(&s, t + 4300 * MS);
    CHECK(!s.closed);

    /* fire season: the dataset stops -> opens */
    c.fire_season = true;
    st_init(&s, &c, 0);
    st_on_trip(&s, 10 * MS, 0x00, 0x02, 100, 1);
    CHECK(s.closed);
    st_tick(&s, 109 * MS);
    CHECK(s.closed);
    st_tick(&s, 111 * MS);
    CHECK(!s.closed && (s.alarms & ST_AL_GOOSE_LOST));

    /* hardwired line, fire season */
    c.hw_line_wired = true;
    st_init(&s, &c, 0);
    int lvl = 0;
    st_on_hwline(&s, 0, lvl);
    uint64_t tt = hw_pattern(&s, 0, 30 * MS, ST_HW_OK_HALF_US, &lvl);
    CHECK(s.hw == ST_HW_OK);
    st_on_trip(&s, tt, 0x00, 0x02, 2010, 1);
    CHECK(s.closed);
    /* the line switches to the TRIP pattern: opens even though the dataset still permits */
    tt = hw_pattern(&s, tt, tt + 80 * MS, ST_HW_TRIP_HALF_US, &lvl);
    CHECK(s.hw == ST_HW_TRIP && !s.closed && s.opens == 1);
    /* back to healthy and a fresh permit: closes */
    tt = hw_pattern(&s, tt, tt + 30 * MS, ST_HW_OK_HALF_US, &lvl);
    st_on_trip(&s, tt, 0x00, 0x02, 2010, 2);
    CHECK(s.hw == ST_HW_OK && s.closed);
    /* the line stops toggling (Pi dead or wire cut): fire season opens within 40 ms + a tick */
    st_tick(&s, tt + 39 * MS);
    CHECK(s.closed);
    st_tick(&s, tt + 41 * MS);
    CHECK(s.hw == ST_HW_STATIC && !s.closed && (s.alarms & ST_AL_HW_STATIC));
    /* a static line never allows a close in fire season */
    st_on_trip(&s, tt + 50 * MS, 0x00, 0x02, 2010, 3);
    CHECK(!s.closed);

    /* normal season with a static line: alarm only, close allowed */
    c.fire_season = false;
    st_init(&s, &c, 0);
    st_tick(&s, 50 * MS);
    CHECK(s.hw == ST_HW_STATIC);
    st_on_trip(&s, 60 * MS, 0x00, 0x02, 2010, 1);
    CHECK(s.closed);
    /* odd edge timing is not taken as a pattern */
    st_init(&s, &c, 0);
    lvl = 0;
    st_on_hwline(&s, 0, 0);
    for (int k = 1; k < 10; k++)
        st_on_hwline(&s, (uint64_t)k * 11 * MS, k & 1);
    CHECK(s.hw == ST_HW_UNKNOWN);
}

static void feed(fe_state *s, double t0, int n, const double amp[3], const double ph[3], unsigned *sends,
                 unsigned *changes)
{
    for (int i = 0; i < n; i++) {
        double t = t0 + i / 4000.0;
        int32_t v[3];
        for (int p = 0; p < 3; p++)
            v[p] = (int32_t)lround(amp[p] * sqrt(2.0) * sin(2 * M_PI * 50.0 * t + ph[p]));
        unsigned r = fe_sample(s, v);
        if (r & FE_SEND)
            (*sends)++;
        if (r & FE_CHANGED)
            (*changes)++;
    }
}

static void test_farend(void)
{
    CHECK(fe_isqrt64(0) == 0 && fe_isqrt64(1) == 1 && fe_isqrt64(99) == 9 && fe_isqrt64(100) == 10);
    CHECK(fe_isqrt64(18446744073709551615ull) == 4294967295u);
    fe_cfg c = { 0x7, 230000, 600 };
    fe_state s;
    fe_init(&s, &c);
    const double bal[3] = { 230000, 230000, 230000 };
    const double ang[3] = { 0, -2 * M_PI / 3, 2 * M_PI / 3 };
    unsigned sends = 0, changes = 0;
    feed(&s, 0, 4000, bal, ang, &sends, &changes);
    CHECK(s.present == 0x7);
    CHECK_NEAR(s.rms_mv[0], 230000, 400);
    CHECK(sends == 248);    /* 4 ms grid over 1 s; the first two grid points come before the first half cycle */
    CHECK(changes == 0);

    /* phase B open, back-fed in phase with A at full magnitude (delta load): not present */
    const double bf_amp[3] = { 230000, 228000, 230000 };
    const double bf_ang[3] = { 0, 0.05, 2 * M_PI / 3 };
    feed(&s, 1.0, 400, bf_amp, bf_ang, &sends, &changes);
    CHECK(changes == 1);
    CHECK(!(s.present & 0x2));
    /* phase A fails too: AB is small, so both A and B are flagged; C stays */
    CHECK((s.present & 0x4) && !(s.present & 0x1));

    /* phase C dead: B-C and C-A are only 1/sqrt(3) of the line-to-line base, so the
     * rule (the simulator's) flags every phase; the per-phase RMS names the dead one */
    fe_init(&s, &c);
    const double cdead[3] = { 230000, 230000, 0 };
    feed(&s, 0, 400, cdead, ang, &sends, &changes);
    CHECK(s.present == 0);
    CHECK(s.rms_mv[2] < 1000 && s.rms_mv[0] > 220000 && s.rms_mv[1] > 220000);
    /* just below and above the 0.6 pu line on every phase */
    fe_init(&s, &c);
    const double low[3] = { 0.59 * 230000, 0.59 * 230000, 0.59 * 230000 };
    feed(&s, 0, 400, low, ang, &sends, &changes);
    CHECK(s.present == 0);
    fe_init(&s, &c);
    const double ok[3] = { 0.61 * 230000, 0.61 * 230000, 0.61 * 230000 };
    feed(&s, 0, 400, ok, ang, &sends, &changes);
    CHECK(s.present == 0x7);
    /* a single-phase node (phase B only): no line-to-line test */
    fe_cfg c1 = { 0x2, 230000, 600 };
    fe_init(&s, &c1);
    feed(&s, 0, 400, bal, ang, &sends, &changes);
    CHECK(s.present == 0x2);
    /* a change is sent at once, off the 4 ms grid */
    fe_init(&s, &c);
    sends = changes = 0;
    feed(&s, 0, 400, bal, ang, &sends, &changes);
    unsigned before = sends;
    feed(&s, 0.1, 40, cdead, ang, &sends, &changes);
    CHECK(changes == 1 && sends - before >= 3);
}

/* lockoutd's line driver (1 ms ticks with jitter) decoded by the station box */
static void test_hwline_pair(void)
{
    CHECK(MIDAIR_HW_OK_HALF_NS == ST_HW_OK_HALF_US * 1000ull);
    CHECK(MIDAIR_HW_TRIP_HALF_NS == ST_HW_TRIP_HALF_US * 1000ull);
    st_cfg c = { .feeder = 1, .fire_season = true, .hw_line_wired = true, .probe_ms = 200, .i_zero_ma = 50 };
    st_state s;
    st_init(&s, &c, 0);
    CHECK(midair_gpio_setup(1, 1) == 0);
    uint32_t seed = 12345;
    int trip = 0, edges = 0, last = -1;
    st_hw seen_after_switch = ST_HW_UNKNOWN;
    for (uint64_t ms = 1; ms < 2000; ms++) {
        seed = seed * 1103515245u + 12345u;
        uint64_t jitter_us = (seed >> 16) % 300;          /* up to 0.3 ms late */
        uint64_t now_us = ms * 1000 + jitter_us;
        if (ms == 1000)
            trip = 1;
        int lvl = midair_gpio_tick(1, trip, now_us * 1000);
        if (lvl != last) {
            edges++;
            last = lvl;
        }
        st_on_hwline(&s, now_us, lvl);
        st_tick(&s, now_us);
        if (ms == 900)
            CHECK(s.hw == ST_HW_OK);
        if (ms == 1070)
            seen_after_switch = s.hw;
    }
    CHECK(seen_after_switch == ST_HW_TRIP);       /* within 70 ms of the switch */
    CHECK(s.hw == ST_HW_TRIP);
    CHECK(edges > 240);
}

/* A fake W5500: 32 blocks of 64 KiB, decodes the 3-byte SPI header, auto-clears Sn_CR,
 * reports MACRAW after OPEN, advances TX_RD on SEND. */
static uint8_t chip[32][65536];
static int fk_sel, fk_hdr_n, fk_block, fk_write;
static uint16_t fk_addr;
static uint8_t fk_hdr[3];
static unsigned fk_sends;

static void fk_select(int on)
{
    fk_sel = on;
    fk_hdr_n = 0;
}

static void fk_effect(void)
{
    uint8_t *s0 = chip[1];
    if (fk_block == 1 && fk_addr == W5500_Sn_CR + 1) {
        if (s0[W5500_Sn_CR] == W5500_Sn_CR_OPEN && (s0[W5500_Sn_MR] & 0x0F) == W5500_Sn_MR_MACRAW)
            s0[W5500_Sn_SR] = W5500_SOCK_MACRAW;
        if (s0[W5500_Sn_CR] == W5500_Sn_CR_SEND)
            fk_sends++;
        s0[W5500_Sn_CR] = 0;
    }
}

static void fk_xfer(const uint8_t *tx, uint8_t *rx, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        uint8_t b = tx ? tx[i] : 0;
        if (fk_hdr_n < 3) {
            fk_hdr[fk_hdr_n++] = b;
            if (fk_hdr_n == 3) {
                fk_addr = (uint16_t)(fk_hdr[0] << 8 | fk_hdr[1]);
                fk_block = fk_hdr[2] >> 3;
                fk_write = (fk_hdr[2] >> 2) & 1;
            }
            if (rx)
                rx[i] = 0;
            continue;
        }
        uint16_t a = fk_addr;
        if (fk_block % 4 == 2 || fk_block % 4 == 3)
            a &= 0x3FFF;            /* 16 KiB socket buffers wrap */
        if (fk_write)
            chip[fk_block][a] = b;
        else if (rx)
            rx[i] = chip[fk_block][a];
        fk_addr++;
        if (fk_write)
            fk_effect();
    }
}

static void fk_delay(unsigned ms)
{
    (void)ms;
}

static void test_w5500(void)
{
    const w5500_io io = { fk_select, fk_xfer };
    const uint8_t mac[6] = { 2, 0x4D, 1, 2, 3, 4 };
    memset(chip, 0, sizeof chip);
    CHECK(w5500_init(&io, mac, fk_delay) == -1);        /* no chip answering */
    chip[0][W5500_VERSIONR] = 0x04;
    CHECK(w5500_init(&io, mac, fk_delay) == 0);
    CHECK(memcmp(&chip[0][W5500_SHAR], mac, 6) == 0);
    CHECK(chip[1][W5500_Sn_MR] == (W5500_Sn_MR_MACRAW | W5500_Sn_MR_MFEN));
    CHECK(chip[1][W5500_Sn_TXBUF_SIZE] == 16 && chip[5][W5500_Sn_TXBUF_SIZE] == 0);
    /* send: data lands at TX_WR in the TX block, TX_WR advances, SEND issued */
    chip[1][W5500_Sn_TX_FSR] = 0x40;                    /* 16 KiB free */
    chip[1][W5500_Sn_TX_WR] = 0x3F;                     /* write pointer near the end: wraps */
    chip[1][W5500_Sn_TX_WR + 1] = 0xF0;
    uint8_t f[60];
    for (int i = 0; i < 60; i++)
        f[i] = (uint8_t)(i + 1);
    CHECK(w5500_send(&io, f, sizeof f) == 0);
    CHECK(chip[2][0x3FF0] == 1 && chip[2][0x3FFF] == 16 && chip[2][0x0000] == 17 && chip[2][43] == 60);
    CHECK(chip[1][W5500_Sn_TX_WR] == 0x40 && chip[1][W5500_Sn_TX_WR + 1] == 0x2C);
    CHECK(fk_sends == 1);
    /* a full TX buffer refuses */
    chip[1][W5500_Sn_TX_FSR] = 0;
    chip[1][W5500_Sn_TX_FSR + 1] = 10;
    CHECK(w5500_send(&io, f, sizeof f) == -1 && fk_sends == 1);
    /* drain: RX_RD moves past everything received */
    chip[1][W5500_Sn_RX_RSR + 1] = 100;
    w5500_drain(&io);
    CHECK(chip[1][W5500_Sn_RX_RD + 1] == 100);
    chip[0][W5500_PHYCFGR] = 1;
    CHECK(w5500_link(&io) == 1);
}

int main(void)
{
    test_w5500();
    test_hwline_pair();
    test_station();
    test_farend();
    return check_report("test_fw");
}
