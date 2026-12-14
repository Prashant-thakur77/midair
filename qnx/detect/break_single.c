/* Single-ended method: no far-end node. Scores the station evidence against a
 * stricter threshold. Uses current drops, the burst at the moment of break and
 * a per-feeder load model. It deliberately does not use a rise in negative- or
 * zero-sequence current (see docs/PRIOR_ART.md). */
#include "break_iface.h"

#include <math.h>

void md_single_features(const md_break_ctx *c, const md_settings *s, double f[MD_SINGLE_W])
{
    double drop_frac = 0.0, others = 0.0, load = 0.0;
    int n_drop = 0;
    for (unsigned p = 0; p < 3; p++) {
        double pre = c->i_pre[p] > 1e-3 ? c->i_pre[p] : 1e-3;
        double d = c->i_pre[p] - c->i_now[p];
        if (c->dropped & (1u << p)) {
            n_drop++;
            if (d / pre > drop_frac)
                drop_frac = d / pre;
            if (s->single_phase_max_a[p] > 0.0) {
                double r = d / s->single_phase_max_a[p];
                if (r > load)
                    load = r;
            }
        } else {
            double r = fabs(d) / pre;
            if (r > others)
                others = r;
        }
    }
    f[MD_SF_DROP_FRAC] = drop_frac > 1.0 ? 1.0 : drop_frac;
    f[MD_SF_BURST] = log10(c->burst_peak > 1.0 ? c->burst_peak : 1.0);
    f[MD_SF_OTHERS] = others > 2.0 ? 2.0 : others;
    f[MD_SF_LOADMODEL] = load > 10.0 ? 10.0 : load;
    f[MD_SF_TWO_PHASE] = n_drop == 2 ? 1.0 : 0.0;
    f[MD_SF_BIAS] = 1.0;
}

static md_bverdict judge(const md_break_ctx *c, const md_settings *s,
                         float *margin, uint32_t *path, uint8_t *phases)
{
    *path = MD_PATH_SINGLE_ENDED;
    *phases = 0;
    *margin = 1.0f;
    if (c->oc_recent) {
        *path |= MD_PATH_OC_RECENT;
        return MD_BV_NOBREAK;
    }
    if (!c->v_healthy) {
        *path |= MD_PATH_V_DIP;
        return MD_BV_NOBREAK;
    }
    if (c->ms_since_event < s->settle_ms ||
        (!c->steady && c->ms_since_event < s->decide_window_ms))
        return MD_BV_WAIT;
    *path |= (uint32_t)(c->dropped & MD_PH_ALL);
    if (!c->dropped) {
        if (c->ms_since_event < s->decide_window_ms)
            return MD_BV_WAIT;
        *path |= MD_PATH_NO_DROP;
        return MD_BV_NOBREAK;
    }
    if (c->dropped == MD_PH_ALL) {
        *path |= MD_PATH_THREE_PHASE;
        return MD_BV_NOBREAK;
    }
    double f[MD_SINGLE_W], score = 0.0;
    md_single_features(c, s, f);
    for (unsigned k = 0; k < MD_SINGLE_W; k++)
        score += s->single_w[k] * f[k];
    if (c->burst_peak >= s->ev_burst)
        *path |= MD_PATH_BURST;
    *path |= MD_PATH_V_HEALTHY;
    double thr = c->strict ? s->single_full_threshold : s->single_threshold;
    double m = score - thr;
    if (m > 0.0) {
        *phases = c->dropped;
        *margin = (float)m;
        return MD_BV_BREAK;
    }
    *margin = (float)-m;
    return MD_BV_NOBREAK;
}

const md_break_method md_break_single = { "single", judge };
