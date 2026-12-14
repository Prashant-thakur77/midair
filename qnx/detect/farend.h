/* Far-end view of one feeder from VPRES messages: the latest present bits and
 * RMS per node, and whether each node is fresh. The replay tool and edged run
 * this same code, so the relay on the target sees what the evaluation saw. */
#ifndef MIDAIR_FAREND_H
#define MIDAIR_FAREND_H

#include <stdbool.h>
#include <stdint.h>

#include "md_types.h"

typedef struct {
    md_farend fe;
    uint64_t last_ns[MD_MAX_FAREND];
    bool seen[MD_MAX_FAREND];
} md_fe_track;

/* phases[i] / v_thr[i] per configured node (n_nodes 0..MD_MAX_FAREND). */
void md_fe_track_init(md_fe_track *t, uint8_t n_nodes, const uint8_t *phases, const float *v_thr);
/* A VPRES message from node at t_ns (receive time). Unknown nodes are ignored. */
void md_fe_track_msg(md_fe_track *t, unsigned node, uint8_t present, const int32_t rms_mv[3], uint64_t t_ns);
/* Refresh ages and the fresh flags at now_ns. A node never heard from is not fresh. */
void md_fe_track_tick(md_fe_track *t, uint64_t now_ns, uint64_t fresh_ns);

#endif
