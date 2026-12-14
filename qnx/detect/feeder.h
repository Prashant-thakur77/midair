/* The per-feeder relay engine: DSP front end, 50/51, 50N/51N, the break
 * state machine, the second layer and the baseline elements. One instance per
 * feeder; feederd, the replay tool, the storm-maker and the tests all drive it
 * through md_feeder_sample(). No heap, no I/O, no clock: time is the sample
 * index. */
#ifndef MIDAIR_FEEDER_H
#define MIDAIR_FEEDER_H

#include "break_iface.h"
#include "dsp.h"
#include "hif.h"
#include "md_types.h"
#include "oc.h"

typedef enum {
    MD_ST_WARMUP = 0,
    MD_ST_NORMAL,
    MD_ST_EVENT,
    MD_ST_HOLDOFF,
    MD_ST_TRIPPED,
    MD_ST_OPEN          /* breaker reported open: nothing to protect, detection held off */
} md_state;

#define MD_NFEAT 40

typedef struct {
    md_settings s;

    /* DSP */
    md_dft dft[MD_NCH];
    md_dft dft_res;                     /* residual current Ia+Ib+Ic */
    md_hp hp[3];
    int32_t hist[3][MD_N];              /* one cycle of raw current, for the superimposed quantity */
    double dsq[3][MD_HP_WIN];
    uint64_t n;                         /* samples taken */
    uint64_t ms;                        /* protection ticks run */

    /* per-millisecond quantities */
    md_cplx ph[MD_NCH];                 /* RMS phasors: A and V */
    md_cplx ires;                       /* residual current phasor (3I0), A */
    md_cplx i0, i1, i2;                 /* sequence currents, A */
    double delta_a[3];                  /* superimposed current RMS over 1/4 cycle, A */
    double hp_a[3], hp_base[3], burst[3];
    md_cplx mem[MD_MEM_MS][MD_NCH];     /* memory phasors, one per ms */

    /* overcurrent */
    md_oc51 oc51[3], oc51n;
    int64_t oc_last_ms;                 /* last pickup or fault-like rise (-1 none) */
    double rise_pk[3];                  /* largest rise of |I| over MD_MEM_BACK_MS, per phase, A */
    int64_t rise_ms[3];                 /* ...and when it was seen */

    /* break state machine */
    md_state state;
    uint64_t ev_sample, ev_ms, holdoff_until_ms;
    uint8_t ev_trigger;
    md_cplx pre[MD_NCH];
    double burst_peak, delta_peak[3];
    uint8_t fe_prev[MD_MAX_FAREND];
    bool fe_prev_valid[MD_MAX_FAREND];
    md_break_ctx ctx;
    uint32_t n_events;
    md_decision last_event;             /* verdict of the last closed event */
    md_decision first_event;            /* verdict of the first event */
    float feat[MD_NFEAT];               /* feature vector at the first event's verdict */
    bool feat_valid;

    /* second layer and baseline 2 */
    md_hif hif;
    uint32_t bc46_ms;

    md_decision trip;                   /* latched first trip */
} md_feeder;

void md_feeder_init(md_feeder *f, const md_settings *s);
/* Feed one sample: x holds Ia Ib Ic Va Vb Vc in 9-2LE units (mA, 10 mV).
 * fe is the far-end state now (may be NULL). Returns true exactly once, on
 * the sample where a trip is decided; f->trip then holds the decision. */
bool md_feeder_sample(md_feeder *f, const int32_t x[MD_NCH], const md_farend *fe);
/* Clear a latched trip or the open hold (after the breaker is closed again). */
void md_feeder_rearm(md_feeder *f);
/* The breaker is open: hold detection off until md_feeder_rearm(). A latched
 * trip stays latched. */
void md_feeder_disarm(md_feeder *f);
/* Copy the six phase channels out of a 9-2LE sample row (never In or Vn). */
void md_phase_channels(const int32_t row8[8], int32_t x[MD_NCH]);
/* Feature vector for the labeller, from the engine's state now. */
void md_features(const md_feeder *f, float out[MD_NFEAT]);

#endif
