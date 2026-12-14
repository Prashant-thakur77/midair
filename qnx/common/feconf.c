#include "feconf.h"

#include <stdio.h>
#include <string.h>

int feconf_load(feconf *c, const char *path, int *bad_line)
{
    memset(c, 0, sizeof *c);
    if (bad_line)
        *bad_line = 0;
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    char line[160];
    int n = 0, bad = 0;
    while (fgets(line, sizeof line, f)) {
        n++;
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r')
            continue;
        unsigned fd, node, ph;
        float vthr;
        if (sscanf(line, "F%u node %u phases %u vthr %f", &fd, &node, &ph, &vthr) != 4 || fd < 1 ||
            fd > MIDAIR_MAX_FEEDERS || node >= FECONF_MAX_NODES || ph < 1 || ph > 7 || !(vthr > 0)) {
            if (!bad && bad_line)
                *bad_line = n;
            bad++;
            continue;
        }
        c->phases[fd - 1][node] = (uint8_t)ph;
        c->vthr[fd - 1][node] = vthr;
        if (node + 1 > c->n_nodes[fd - 1])
            c->n_nodes[fd - 1] = (uint8_t)(node + 1);
        if (fd > c->n_feeders)
            c->n_feeders = fd;
    }
    fclose(f);
    if (!bad)
        for (unsigned k = 0; k < c->n_feeders; k++)
            for (unsigned i = 0; i < c->n_nodes[k]; i++)
                if (!c->phases[k][i]) {
                    bad++;  /* a gap in the node numbers: node i never configured */
                    if (bad_line)
                        *bad_line = 0;
                }
    return bad ? -2 : 0;
}
