/* linecheck: the pre-close test, run on request from lockoutd. */
#ifndef MIDAIR_LINECHECK_H
#define MIDAIR_LINECHECK_H

#include <stdbool.h>
#include <stdint.h>

#define LC_MAX_NODES 4

/* What the far end has reported during one probe. */
typedef struct {
    uint8_t seen[LC_MAX_NODES];     /* union of phases reported present */
    bool full[LC_MAX_NODES];        /* one message had every configured phase */
    unsigned msgs[LC_MAX_NODES];    /* messages counted */
} lc_probe_view;

/* Count one VPRES message from node during the probe window. */
void lc_observe(lc_probe_view *v, unsigned node, uint8_t want, uint8_t present, const int32_t rms_mv[3], float vthr);
/* PASS (true) when every node had one message with all its phases. On FAIL,
 * missing = phases never seen at the failing nodes, span_hint = first failing node. */
bool lc_verdict(const lc_probe_view *v, unsigned n_nodes, const uint8_t *want, uint8_t *missing, int32_t *span_hint);

int linecheck_main(int argc, char **argv);

#endif
