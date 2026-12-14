/* Offline replay of one feeder's recorded samples and far-end messages
 * through the engine. Used by the host replay tool and the Python binding;
 * the engine code is the same object code feederd links. */
#ifndef MIDAIR_REPLAY_H
#define MIDAIR_REPLAY_H

#include <stddef.h>

#include "feeder.h"

typedef struct {
    uint64_t t_ns;              /* arrival time at the relay */
    uint8_t node;               /* 0-based far-end node */
    uint8_t present;            /* MD_PH_* bits */
    int32_t rms_mv[3];
} md_vpres_msg;

typedef struct {
    uint8_t n_nodes;
    uint8_t phases[MD_MAX_FAREND];
    float v_thr[MD_MAX_FAREND]; /* presence threshold per node, volts */
} md_farend_cfg;

typedef struct {
    md_decision trip;           /* first trip (trip == false if none) */
    md_decision first_event;    /* verdict of the first break-detector event */
    uint32_t n_events;
    bool feat_valid;
    float feat[MD_NFEAT];       /* features at the trip, else at the first event's verdict */
    uint64_t samples;           /* samples processed */
    md_decision closest;        /* non-trip verdict with the highest margin (nearest to a trip) */
    uint32_t n_closed;          /* non-trip verdicts seen */
} md_replay_result;

/* rows8: n rows of 8 int32 (Ia Ib Ic In Va Vb Vc Vn); In and Vn are ignored.
 * v: nv far-end messages sorted by t_ns. Stops at the first trip.
 * Returns 0, or -1 on bad arguments. */
int md_replay(const md_settings *s, const md_farend_cfg *cfg, const int32_t *rows8, uint64_t n,
              const md_vpres_msg *v, uint32_t nv, md_replay_result *r);

/* Sizes of the public structs, so a foreign-function binding can check its
 * layout: 0 settings, 1 decision, 2 replay result, 3 VPRES message,
 * 4 far-end config, 5 feeder engine, 6 DFT state. 0 for anything else. */
size_t md_abi_size(int which);

#endif
