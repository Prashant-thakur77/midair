/* Feature vector for the labeller. Computed from the engine's state at the
 * verdict of an event. The labeller only names events for the crew ticket;
 * it has no path to a trip. Every feature is a ratio, a per-unit value, a
 * flag or a time: nothing depends on the feeder's size, so a model trained on
 * one feeder can be used on another. */
#include "feeder.h"

#include <math.h>
#include <string.h>

static float ratio(double a, double b)
{
    return (float)(b > 1e-6 ? a / b : 0.0);
}

void md_features(const md_feeder *f, float out[MD_NFEAT])
{
    const md_break_ctx *c = &f->ctx;
    memset(out, 0, sizeof(float) * MD_NFEAT);
    double iref = 1e-3;
    for (unsigned p = 0; p < 3; p++)
        if (c->i_pre[p] > iref)
            iref = c->i_pre[p];

    md_cplx pre_i[3] = { f->pre[MD_IA], f->pre[MD_IB], f->pre[MD_IC] };
    md_cplx z0, p1, n2;
    md_seq(pre_i, &z0, &p1, &n2);

    unsigned k = 0;
    for (unsigned p = 0; p < 3; p++)
        out[k++] = ratio(c->i_pre[p], iref);                       /* 0-2 */
    for (unsigned p = 0; p < 3; p++)
        out[k++] = ratio(c->i_now[p], iref);                       /* 3-5 */
    for (unsigned p = 0; p < 3; p++)
        out[k++] = ratio(c->i_now[p] - c->i_pre[p], c->i_pre[p] > 1.0 ? c->i_pre[p] : 1.0); /* 6-8 */
    for (unsigned p = 0; p < 3; p++)
        out[k++] = (float)c->v_now_pu[p];                          /* 9-11 */
    for (unsigned p = 0; p < 3; p++)
        out[k++] = (float)(c->v_now_pu[p] - c->v_pre_pu[p]);       /* 12-14 */
    out[k++] = (float)log10(c->burst_peak > 1.0 ? c->burst_peak : 1.0); /* 15 */
    out[k++] = ratio(md_abs(f->i0), iref);                         /* 16 */
    out[k++] = ratio(md_abs(f->i1), iref);                         /* 17 */
    out[k++] = ratio(md_abs(f->i2), iref);                         /* 18 */
    out[k++] = ratio(md_abs(z0), iref);                            /* 19 */
    out[k++] = ratio(md_abs(p1), iref);                            /* 20 */
    out[k++] = ratio(md_abs(n2), iref);                            /* 21 */
    unsigned nd = 0;
    for (unsigned p = 0; p < 3; p++)
        nd += (c->dropped >> p) & 1u;
    out[k++] = (float)nd;                                          /* 22 */
    out[k++] = c->oc_recent ? 1.0f : 0.0f;                         /* 23 */
    out[k++] = (c->trigger & MD_TRIG_FAREND) ? 1.0f : 0.0f;        /* 24 */
    /* Far-end picture as fractions, so a feeder with more nodes or phases
     * gives the same numbers for the same kind of event. */
    unsigned lost = 0, had = 0, fresh = 0;
    if (c->farend)
        for (unsigned i = 0; i < c->farend->n_nodes && i < MD_MAX_FAREND; i++) {
            if (!c->farend->node[i].fresh)
                continue;
            fresh = 1;
            uint8_t pre = (uint8_t)(c->fe_pre[i] & c->farend->node[i].phases);
            uint8_t l = (uint8_t)(pre & (uint8_t)~c->farend->node[i].present);
            for (unsigned p = 0; p < 3; p++) {
                lost += (l >> p) & 1u;
                had += (pre >> p) & 1u;
            }
        }
    out[k++] = ratio(lost, had);                                   /* 25: share of live far-end phases lost */
    out[k++] = (float)fresh;                                       /* 26: far-end data present */
    out[k++] = (float)c->ms_since_event / 100.0f;                  /* 27 */
    out[k++] = (c->trigger & MD_TRIG_BURST) ? 1.0f : 0.0f;         /* 28 */
    for (unsigned p = 0; p < 3; p++) {                             /* 29-31: cos of the angle change */
        md_cplx a = f->pre[MD_IA + p], b = f->ph[MD_IA + p];
        double ma = md_abs(a), mb = md_abs(b);
        out[k++] = (float)(ma > 1e-6 && mb > 1e-6 ? (a.re * b.re + a.im * b.im) / (ma * mb) : 0.0);
    }
    out[k++] = ratio(f->hif.last_rise, iref);                      /* 32: 3rd-harmonic rise per unit */
    out[k++] = (float)f->hif.n_flagged;                            /* 33 */
    for (unsigned p = 0; p < 3; p++)
        out[k++] = ratio(f->delta_peak[p], iref);                  /* 34-36 */
    double acc = f->oc51n.acc;
    for (unsigned p = 0; p < 3; p++)
        if (f->oc51[p].acc > acc)
            acc = f->oc51[p].acc;
    out[k++] = (float)acc;                                         /* 37 */
    out[k++] = ratio(iref, f->s.oc51_pickup_a);                    /* 38: load per unit of the 51 pickup */
    out[k++] = ratio(md_abs(f->ires), iref);                       /* 39 */
}
