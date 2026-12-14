/* Far-end method: a phase that dropped at the station and lost its voltage at
 * a fresh far-end node, with healthy station voltages and no overcurrent, is a
 * broken conductor; if the far end still sees the phase it was a load change.
 * See docs/PRIOR_ART.md: this file is the swappable piece. */
#include "break_iface.h"

static float rel(float rms, float thr)
{
    return thr > 0.0f ? (rms - thr) / thr : 0.0f;
}

static md_bverdict judge(const md_break_ctx *c, const md_settings *s,
                         float *margin, uint32_t *path, uint8_t *phases)
{
    const md_farend *fe = c->farend;
    uint8_t lost = 0, covered = 0, stale = 0;
    float lost_m = 1.0f, pres_m = 1.0f;

    *path = 0;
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
    for (unsigned i = 0; fe && i < fe->n_nodes && i < MD_MAX_FAREND; i++) {
        uint8_t ph = fe->node[i].phases;
        if (!fe->node[i].fresh) {
            stale |= ph;
            continue;
        }
        covered |= ph;
        uint8_t l = (uint8_t)(c->fe_pre[i] & (uint8_t)~fe->node[i].present & ph);
        lost |= l;
        for (unsigned p = 0; p < 3; p++) {
            float r = rel(fe->node[i].rms_v[p], fe->node[i].v_thr);
            if (l & (1u << p)) {
                if (-r < lost_m)
                    lost_m = -r;
            } else if ((c->dropped & (1u << p)) && (fe->node[i].present & (1u << p))) {
                if (r < pres_m)
                    pres_m = r;
            }
        }
    }
    if (stale)
        *path |= MD_PATH_FAREND_STALE;
    *path |= (uint32_t)(c->dropped & MD_PH_ALL);   /* MD_PATH_DROP_x share bit positions */

    if (lost) {
        /* A far-end loss is only trusted once a fault would have shown itself. */
        if (c->ms_since_event < 5u)
            return MD_BV_WAIT;
        *path |= MD_PATH_FAREND_LOST | MD_PATH_V_HEALTHY;
        if (c->trigger & MD_TRIG_FAREND)
            *path |= MD_PATH_FAREND_EVENT;
        /* a two-phase node loses both phases of a collapsed pair; the station drop names the phase */
        *phases = (lost & c->dropped) ? (uint8_t)(lost & c->dropped) : lost;
        *margin = lost_m;
        return MD_BV_BREAK;
    }
    /* judge currents once they have settled, or at the end of the window */
    if (c->ms_since_event < s->settle_ms ||
        (!c->steady && c->ms_since_event < s->decide_window_ms))
        return MD_BV_WAIT;
    if (!c->dropped) {
        if (c->ms_since_event < s->decide_window_ms)
            return MD_BV_WAIT;
        *path |= MD_PATH_NO_DROP;
        return MD_BV_NOBREAK;
    }
    if ((c->dropped & covered) == 0) {
        /* nothing fresh measures the dropped phases */
        *path |= MD_PATH_FAREND_STALE;
        *margin = 0.0f;
        return MD_BV_NOBREAK;
    }
    if (c->ms_since_event < s->decide_window_ms)
        return MD_BV_WAIT;
    *path |= MD_PATH_FAREND_PRES | MD_PATH_V_HEALTHY;
    *margin = pres_m;
    return MD_BV_NOBREAK;
}

const md_break_method md_break_far = { "farend", judge };
