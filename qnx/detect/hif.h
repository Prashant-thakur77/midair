/* Second layer: a conductor arcing on the ground (high-impedance fault).
 * Runs once per cycle on the residual current Ia+Ib+Ic: a 3rd-harmonic rise
 * over a learned baseline together with cycle-to-cycle randomness, counted
 * over a sliding window of cycles. */
#ifndef MIDAIR_HIF_H
#define MIDAIR_HIF_H

#include <stdbool.h>
#include <stdint.h>

#include "md_types.h"

#define MD_HIF_MAX_WIN 32

typedef struct {
    uint32_t cycles;            /* cycles seen */
    double h3_base, fund_base;  /* learned baseline (A) */
    double h3_prev, fund_prev;
    uint8_t flags[MD_HIF_MAX_WIN];
    uint32_t pos;
    uint32_t n_flagged;         /* flagged cycles in the window */
    double last_rise, last_var; /* for the feature vector */
} md_hif;

void md_hif_init(md_hif *h);
/* One cycle of residual fundamental and 3rd harmonic (A RMS). Returns true
 * when the arc pattern is confirmed. */
bool md_hif_cycle(md_hif *h, double fund_a, double h3_a, const md_settings *s);

#endif
