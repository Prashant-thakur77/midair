/* Far-end node configuration shared by edged and linecheck.
 * One line per node:  F<feeder> node <n> phases <mask 1..7> vthr <volts>
 * Lines starting with '#' and empty lines are ignored. */
#ifndef MIDAIR_FECONF_H
#define MIDAIR_FECONF_H

#include <stdint.h>

#include "msgs.h"

#define FECONF_MAX_NODES 4

typedef struct {
    unsigned n_feeders;                                  /* highest feeder number seen */
    uint8_t n_nodes[MIDAIR_MAX_FEEDERS];
    uint8_t phases[MIDAIR_MAX_FEEDERS][FECONF_MAX_NODES];
    float vthr[MIDAIR_MAX_FEEDERS][FECONF_MAX_NODES];   /* phase RMS presence threshold, volts */
} feconf;

/* 0 = loaded, -1 = cannot open (errno set), -2 = at least one bad line
 * (*bad_line holds the first one's number). */
int feconf_load(feconf *c, const char *path, int *bad_line);

#endif
