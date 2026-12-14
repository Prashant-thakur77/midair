/* Offline replay. See replay.h. */
#include "replay.h"

#include <string.h>

int md_replay(const md_settings *s, const md_farend_cfg *cfg, const int32_t *rows8, uint64_t n,
              const md_vpres_msg *v, uint32_t nv, md_replay_result *r)
{
    if (!s || !r || (!rows8 && n) || (!v && nv) || (cfg && cfg->n_nodes > MD_MAX_FAREND))
        return -1;
    md_feeder f;
    md_farend fe;
    uint64_t last_ns[MD_MAX_FAREND];
    bool seen[MD_MAX_FAREND];
    memset(r, 0, sizeof *r);
    memset(&fe, 0, sizeof fe);
    memset(seen, 0, sizeof seen);
    memset(last_ns, 0, sizeof last_ns);
    md_feeder_init(&f, s);
    if (cfg) {
        fe.n_nodes = cfg->n_nodes;
        for (unsigned i = 0; i < cfg->n_nodes; i++) {
            fe.node[i].phases = cfg->phases[i];
            fe.node[i].v_thr = cfg->v_thr[i];
        }
    }
    uint32_t vi = 0;
    const uint64_t fresh_ns = (uint64_t)s->farend_fresh_us * 1000u;
    for (uint64_t i = 0; i < n; i++) {
        uint64_t t_ns = i * (1000000000u / MD_FS_HZ);
        while (vi < nv && v[vi].t_ns <= t_ns) {
            const md_vpres_msg *m = &v[vi++];
            if (m->node >= fe.n_nodes)
                continue;
            fe.node[m->node].present = (uint8_t)(m->present & fe.node[m->node].phases);
            for (unsigned p = 0; p < 3; p++)
                fe.node[m->node].rms_v[p] = (float)m->rms_mv[p] / 1000.0f;
            last_ns[m->node] = m->t_ns;
            seen[m->node] = true;
        }
        for (unsigned k = 0; k < fe.n_nodes; k++) {
            uint64_t age = seen[k] ? t_ns - last_ns[k] : UINT64_MAX;
            fe.node[k].fresh = seen[k] && age <= fresh_ns;
            fe.node[k].age_us = seen[k] ? (uint32_t)(age / 1000u) : UINT32_MAX;
        }
        int32_t x[MD_NCH];
        md_phase_channels(rows8 + i * 8, x);
        if (md_feeder_sample(&f, x, fe.n_nodes ? &fe : NULL)) {
            r->trip = f.trip;
            r->samples = i + 1;
            break;
        }
        r->samples = i + 1;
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
