/* Offline replay. See replay.h. */
#include "replay.h"

#include <string.h>

#include "farend.h"

int md_replay(const md_settings *s, const md_farend_cfg *cfg, const int32_t *rows8, uint64_t n,
              const md_vpres_msg *v, uint32_t nv, md_replay_result *r)
{
    if (!s || !r || (!rows8 && n) || (!v && nv) || (cfg && cfg->n_nodes > MD_MAX_FAREND))
        return -1;
    md_feeder f;
    md_fe_track tr;
    memset(r, 0, sizeof *r);
    md_feeder_init(&f, s);
    if (cfg)
        md_fe_track_init(&tr, cfg->n_nodes, cfg->phases, cfg->v_thr);
    else
        md_fe_track_init(&tr, 0, NULL, NULL);
    uint32_t vi = 0, seen = 0;
    const uint64_t fresh_ns = (uint64_t)s->farend_fresh_us * 1000u;
    const md_farend *fe = &tr.fe;
    for (uint64_t i = 0; i < n; i++) {
        uint64_t t_ns = i * (1000000000u / MD_FS_HZ);
        while (vi < nv && v[vi].t_ns <= t_ns) {
            const md_vpres_msg *m = &v[vi++];
            md_fe_track_msg(&tr, m->node, m->present, m->rms_mv, m->t_ns);
        }
        md_fe_track_tick(&tr, t_ns, fresh_ns);
        int32_t x[MD_NCH];
        md_phase_channels(rows8 + i * 8, x);
        bool tripped = md_feeder_sample(&f, x, fe->n_nodes ? fe : NULL);
        if (f.n_events != seen) {
            seen = f.n_events;
            if (!f.last_event.trip && (r->n_closed == 0 || f.last_event.margin > r->closest.margin))
                r->closest = f.last_event;
            if (!f.last_event.trip)
                r->n_closed++;
        }
        r->samples = i + 1;
        if (tripped) {
            r->trip = f.trip;
            md_features(&f, f.feat);     /* the labeller names the event that tripped */
            f.feat_valid = true;
            break;
        }
    }
    r->first_event = f.first_event;
    r->n_events = f.n_events;
    r->feat_valid = f.feat_valid;
    memcpy(r->feat, f.feat, sizeof r->feat);
    return 0;
}

size_t md_abi_size(int which)
{
    switch (which) {
    case 0: return sizeof(md_settings);
    case 1: return sizeof(md_decision);
    case 2: return sizeof(md_replay_result);
    case 3: return sizeof(md_vpres_msg);
    case 4: return sizeof(md_farend_cfg);
    case 5: return sizeof(md_feeder);
    case 6: return sizeof(md_dft);
    default: return 0;
    }
}
