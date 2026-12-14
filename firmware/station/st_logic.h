/* Station box breaker logic (Nucleo-H743ZI2), with no hardware access, so the
 * host tests run the same code that is flashed.
 *
 * Inputs: GOOSE TRIP and PROBE datasets from the relay, the hardwired trip
 * line from the Pi, the break-wire input, the phase currents, and time.
 * Outputs: the main breaker contact, the probe contact (through 100 ohm),
 * the source driver enable, when to publish BKR, and a timing record that the
 * box measures on its own clock (break -> trip received -> contact command ->
 * current zero).
 *
 * Opening rules (any one opens the main contact at once):
 *   - the TRIP dataset has this feeder's trip bit set
 *   - the hardwired line shows the TRIP pattern
 *   - fire season, and the relay is lost: TRIP dataset older than its
 *     time-allowed-to-live, or the hardwired line has stopped toggling
 * In normal season a lost relay raises an alarm and the line stays as it is
 * (the same rule lockoutd applies to a BLIND feeder).
 * Closing needs all of: the TRIP dataset alive, trip bit clear, close-permit
 * set, the hardwired line not showing TRIP, and in fire season the hardwired
 * line showing the healthy pattern (when the line is wired).
 *
 * Hardwired line: lockoutd toggles it every 5 ms while the feeder may stay
 * closed and every 20 ms while it must be open. No edges for 40 ms means the
 * relay is gone or the wire is cut: those two cannot be told apart, and both
 * are "relay lost". */
#ifndef MIDAIR_ST_LOGIC_H
#define MIDAIR_ST_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

#define ST_HW_OK_HALF_US 5000u
#define ST_HW_TRIP_HALF_US 20000u
#define ST_HW_STATIC_US 40000u

typedef enum { ST_HW_UNKNOWN = 0, ST_HW_OK, ST_HW_TRIP, ST_HW_STATIC } st_hw;

/* alarm bits */
#define ST_AL_GOOSE_LOST 1u     /* TRIP dataset older than its TAL */
#define ST_AL_HW_STATIC 2u      /* hardwired line stopped toggling */
#define ST_AL_NEVER_HEARD 4u    /* no TRIP dataset since power-up */

typedef struct {
    uint8_t feeder;             /* 1..8: which bit of the datasets is ours */
    bool fire_season;
    bool hw_line_wired;         /* false: ignore the hardwired line entirely */
    uint32_t probe_ms;          /* probe contact closed this long (200) */
    int32_t i_zero_ma;          /* |i| below this on all phases = current zero */
} st_cfg;

typedef struct {
    uint64_t t_break_us;        /* break wire opened (0 = not seen) */
    uint64_t t_trip_rx_us;      /* first frame with our trip bit after the break */
    uint64_t t_open_us;         /* main contact commanded open */
    uint64_t t_izero_us;        /* all phase currents below i_zero_ma */
    uint32_t trip_stnum;
    uint8_t open_reason;        /* ST_OPEN_* */
} st_timing;

#define ST_OPEN_GOOSE 1
#define ST_OPEN_HWLINE 2
#define ST_OPEN_RELAY_LOST 3

typedef struct {
    st_cfg c;
    /* outputs */
    bool closed;                /* main contact */
    bool probing;               /* probe contact */
    bool publish;               /* BKR changed: publish now (retransmission restarts) */
    /* TRIP dataset */
    bool goose_seen;
    bool trip_bit, permit_bit;
    uint64_t goose_deadline_us;
    uint32_t stnum;
    /* hardwired line */
    st_hw hw;
    int hw_level;
    uint64_t hw_last_edge_us;
    st_hw hw_cand;
    int hw_cand_n;
    /* probe */
    uint64_t probe_end_us;
    /* timing record */
    st_timing tm;
    bool tm_open;               /* a record is being filled */
    bool tm_ready;              /* complete, waiting for st_take_timing */
    st_timing done;
    uint32_t alarms;
    uint32_t opens, closes, probes;
} st_state;

void st_init(st_state *s, const st_cfg *c, uint64_t now_us);
/* A decoded TRIP dataset. */
void st_on_trip(st_state *s, uint64_t now_us, uint8_t trip_bits, uint8_t permit_bits, uint32_t tal_ms,
                uint32_t stnum);
/* A decoded PROBE dataset. */
void st_on_probe(st_state *s, uint64_t now_us, uint8_t probe_bits);
/* Hardwired line level after the opto (1 = LED on). Call on every edge (or poll). */
void st_on_hwline(st_state *s, uint64_t now_us, int level);
/* Break wire opened (EXTI). */
void st_on_break(st_state *s, uint64_t now_us);
/* One sample of the three phase currents (mA). */
void st_on_current(st_state *s, uint64_t now_us, const int32_t i_ma[3]);
/* Timeouts: TAL, line static, probe end. Call at least every millisecond. */
void st_tick(st_state *s, uint64_t now_us);
/* Driver (source) enabled whenever the main or the probe contact is closed. */
bool st_driver_enable(const st_state *s);
/* A finished timing record, once. */
bool st_take_timing(st_state *s, st_timing *out);

#endif
