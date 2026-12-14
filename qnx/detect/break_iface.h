/* Swappable break-detection methods.
 *
 * The break state machine (break_state.c) detects the event, builds an
 * md_break_ctx once per millisecond while the event is open, and asks the
 * feeder's method for a verdict. A method is one file implementing
 * md_break_method; replacing it touches nothing else. */
#ifndef MIDAIR_BREAK_IFACE_H
#define MIDAIR_BREAK_IFACE_H

#include "md_types.h"

typedef enum {
    MD_BV_WAIT = 0,     /* not enough evidence yet; ask again next millisecond */
    MD_BV_BREAK,        /* conductor break: trip */
    MD_BV_NOBREAK       /* load change, fault handed to 50/51, or other: no break trip */
} md_bverdict;

/* Everything a method may use. Built by break_state.c from the DSP front end. */
typedef struct {
    uint32_t ms_since_event;
    double i_pre[3];            /* phase current RMS before the event (memory phasors), A */
    double i_now[3];            /* phase current RMS now, A */
    double v_pre_pu[3];         /* station phase voltage before the event, per unit */
    double v_now_pu[3];         /* station phase voltage now, per unit */
    double burst_peak;          /* peak residual-to-fundamental ratio since the event */
    double i2_over_i1;          /* negative/positive sequence current ratio now (baselines only) */
    bool oc_recent;             /* any overcurrent pickup within the lookback window */
    uint8_t dropped;            /* MD_PH_* bits that meet the drop rule */
    uint8_t load_model_risk;    /* MD_PH_* bits where this feeder has large single-phase loads */
    const md_farend *farend;
} md_break_ctx;

typedef struct {
    const char *name;
    /* Return a verdict. *margin is signed confidence in the verdict
     * (>0 confident; near 0 means close to the opposite decision); *path gets MD_PATH_* bits. */
    md_bverdict (*judge)(const md_break_ctx *ctx, const md_settings *s, float *margin, uint32_t *path);
} md_break_method;

extern const md_break_method md_break_far;      /* break_far.c */
extern const md_break_method md_break_single;   /* break_single.c */

#endif
