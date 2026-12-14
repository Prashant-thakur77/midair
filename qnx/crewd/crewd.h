/* crewd: the control-room HMI server. Serves the HMI's static files, a
 * WebSocket with the live state of every feeder at 10 Hz, the last 200 ms of
 * waveforms of the feeder a screen watches, the recorder's COMTRADE files,
 * and the evidence files. The only command it can send is a crew close
 * request to lockoutd, which decides; crewd shows the reply in words.
 *
 * One thread, poll(), fixed buffers allocated at start: a slow or hostile
 * browser can only lose its own frames. */
#ifndef MIDAIR_CREWD_H
#define MIDAIR_CREWD_H

#include <stddef.h>

#include "tables.h"

/* The state message for n feeders from copies of their blocks (any may be
 * NULL). Exposed for the selftest. Returns the length or -1 if cap is short. */
int cw_state_feeder_json(char *buf, size_t cap, int feeder, const midair_status *st, uint64_t now_ns);

int crewd_main(int argc, char **argv);

#endif
