/* Swappable break-detection methods.
 *
 * The feeder engine (feeder.c) detects the event, builds an md_break_ctx
 * once per millisecond while the event is open, and asks the feeder's
 * method for a verdict. A method is one file implementing md_break_method;
 * replacing it touches nothing else. */
#ifndef MIDAIR_BREAK_IFACE_H
#define MIDAIR_BREAK_IFACE_H

#include "md_types.h"

typedef enum {
    MD_BV_WAIT = 0,     /* not enough evidence yet; ask again next millisecond */
    MD_BV_BREAK,        /* conductor break: trip */
    MD_BV_NOBREAK       /* load change, fault handed to 50/51, or other: no break trip */
} md_bverdict;

/* What started the event. */
#define MD_TRIG_CURRENT 0x1u    /* superimposed current on a phase */
#define MD_TRIG_BURST   0x2u    /* high-frequency burst */
#define MD_TRIG_FAREND  0x4u    /* far-end node lost a phase */

/* Everything a method may use. Built by feeder.c from the DSP front end. */
typedef struct {
    uint32_t ms_since_event;
    uint8_t trigger;            /* MD_TRIG_* bits */
    double i_pre[3];            /* phase current RMS before the event (memory phasors), A */
    double i_now[3];            /* phase current RMS now, A */
    double v_pre_pu[3];         /* station phase voltage before the event, per unit */
    double v_now_pu[3];         /* station phase voltage now, per unit */
    double burst_peak;          /* peak burst ratio since the event */
    bool oc_recent;             /* overcurrent pickup or fault-like rise in the lookback window */
    bool v_healthy;             /* every station voltage above the healthy level */
    bool steady;                /* the superimposed currents have settled (one cycle past the change) */
    bool strict;                /* single-ended scoring as a fallback inside the full method */
    uint8_t dropped;            /* MD_PH_* bits that meet the drop rule */
    double rise_pk_a[3];        /* largest current rise per phase in fault_rise_ms, A */
    uint8_t fe_pre[MD_MAX_FAREND];  /* far-end present bits just before the event */
    const md_farend *farend;
} md_break_ctx;

typedef struct {
    const char *name;
    /* Return a verdict. *margin is signed confidence in the verdict
     * (>0 confident; near 0 means close to the opposite decision); *path gets MD_PATH_* bits.
     * *phases gets the phases a BREAK verdict trips for. */
    md_bverdict (*judge)(const md_break_ctx *ctx, const md_settings *s,
                         float *margin, uint32_t *path, uint8_t *phases);
} md_break_method;

extern const md_break_method md_break_far;      /* break_far.c */
extern const md_break_method md_break_single;   /* break_single.c */

/* Single-ended evidence features (shared with the labeller and the tuner). */
#define MD_SF_DROP_FRAC   0   /* largest drop / its pre-event current */
#define MD_SF_BURST       1   /* log10 of the burst ratio peak */
#define MD_SF_OTHERS      2   /* largest relative change on a phase that did not drop */
#define MD_SF_LOADMODEL   3   /* largest drop / largest switchable single-phase load on that phase */
#define MD_SF_TWO_PHASE   4   /* 1 when exactly two phases dropped */
#define MD_SF_BIAS        5   /* always 1 */
void md_single_features(const md_break_ctx *ctx, const md_settings *s, double f[MD_SINGLE_W]);

#endif
