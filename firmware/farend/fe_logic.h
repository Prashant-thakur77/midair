/* Far-end voltage-presence node (W5500-EVB-Pico), with no hardware access.
 *
 * The same rule as the simulator's far-end model (host/sim/synth.py):
 * every half cycle (40 samples at 4 kHz, 50 Hz) the RMS of each configured
 * phase and of each line-to-line difference over that half cycle is computed;
 * a phase is present when its own RMS is above 0.6 pu AND its line-to-line
 * RMS to every other configured phase is above 0.6 x sqrt(3) pu. The second
 * test catches an open phase back-fed through a delta load: full magnitude,
 * but in phase with a neighbour.
 * VPRES is sent every 4 ms with the latest evaluation, and at once when an
 * evaluation changes the present bits.
 * Integer only (the RP2040 has no FPU): inputs in millivolts, sums of squares
 * in 64 bits, thresholds compared as squares. */
#ifndef MIDAIR_FE_LOGIC_H
#define MIDAIR_FE_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

#define FE_HALF 40              /* samples per half cycle at 4 kHz, 50 Hz */
#define FE_PERIOD 16            /* samples between periodic sends (4 ms) */

typedef struct {
    uint8_t phases;             /* configured phases, bit 0 = A */
    int32_t v_ln_nom_mv;        /* nominal phase-to-neutral RMS, mV */
    uint16_t pu_thr_milli;      /* presence threshold in 1/1000 pu (600) */
} fe_cfg;

#define FE_SEND 1u              /* send VPRES now */
#define FE_CHANGED 2u           /* ... because the present bits changed (new stNum) */

typedef struct {
    fe_cfg c;
    int64_t thr_ln_sq;          /* (thr x vnom)^2 x FE_HALF */
    int64_t thr_ll_sq;          /* 3 x that */
    int64_t sq[3], ll[3];       /* running sums over the current half cycle: AB, BC, CA */
    unsigned n;                 /* samples in the current half cycle */
    unsigned since_send;
    bool evaluated;             /* at least one half cycle done */
    uint8_t present;
    int32_t rms_mv[3];
    uint32_t evals, changes;
} fe_state;

void fe_init(fe_state *s, const fe_cfg *c);
/* One sample (phase-to-neutral, mV). Returns FE_SEND / FE_CHANGED bits. */
unsigned fe_sample(fe_state *s, const int32_t v_mv[3]);
uint32_t fe_isqrt64(uint64_t x);

#endif
