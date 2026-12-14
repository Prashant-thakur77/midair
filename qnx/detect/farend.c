/* Far-end tracking. See farend.h. */
#include "farend.h"

#include <string.h>

void md_fe_track_init(md_fe_track *t, uint8_t n_nodes, const uint8_t *phases, const float *v_thr)
{
    memset(t, 0, sizeof *t);
    if (n_nodes > MD_MAX_FAREND)
        n_nodes = MD_MAX_FAREND;
    t->fe.n_nodes = n_nodes;
    for (unsigned i = 0; i < n_nodes; i++) {
        t->fe.node[i].phases = phases[i];
        t->fe.node[i].v_thr = v_thr ? v_thr[i] : 0.0f;
    }
}

void md_fe_track_msg(md_fe_track *t, unsigned node, uint8_t present, const int32_t rms_mv[3], uint64_t t_ns)
{
    if (node >= t->fe.n_nodes)
        return;
    t->fe.node[node].present = (uint8_t)(present & t->fe.node[node].phases);
    for (unsigned p = 0; p < 3; p++)
        t->fe.node[node].rms_v[p] = (float)rms_mv[p] / 1000.0f;
    t->last_ns[node] = t_ns;
    t->seen[node] = true;
}

void md_fe_track_tick(md_fe_track *t, uint64_t now_ns, uint64_t fresh_ns)
{
    for (unsigned k = 0; k < t->fe.n_nodes; k++) {
        uint64_t age = t->seen[k] ? (now_ns > t->last_ns[k] ? now_ns - t->last_ns[k] : 0) : UINT64_MAX;
        t->fe.node[k].fresh = t->seen[k] && age <= fresh_ns;
        t->fe.node[k].age_us = t->seen[k] ? (uint32_t)(age / 1000u) : UINT32_MAX;
    }
}
