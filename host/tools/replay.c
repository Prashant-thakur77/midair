/* replay: run an .mdw recording (the file svpub plays) through the relay
 * engine offline, one feeder at a time, and print one JSON line per feeder.
 *
 * usage: replay [-c settings.conf] [-m mode] [-t vthr_volts] file.mdw
 *
 * The engine is libmidair_detect, the same code feederd runs. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "replay.h"
#include "settings.h"

#define MAX_FEEDERS 8

typedef struct {
    uint8_t n_nodes, node_phases[4], probe_missing[4], break_phase;
    double t_break;
} feeder_hdr;

static int rd(FILE *f, void *p, size_t n)
{
    return fread(p, 1, n, f) == n ? 0 : -1;
}

static uint32_t le32(const uint8_t *b)
{
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = n >= 0 ? malloc((size_t)n + 1) : NULL;
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) {
        free(b);
        b = NULL;
    }
    if (b)
        b[n] = '\0';
    fclose(f);
    return b;
}

static void print_decision(const char *key, const md_decision *d)
{
    printf("\"%s\":{\"trip\":%s,\"cause\":\"%s\",\"phases\":%u,\"sample_event\":%llu,"
           "\"sample_decision\":%llu,\"margin\":%.4f,\"path\":%u}",
           key, d->trip ? "true" : "false", md_cause_name(d->cause), d->phases,
           (unsigned long long)d->sample_event, (unsigned long long)d->sample_decision,
           (double)d->margin, d->path);
}

int main(int argc, char **argv)
{
    const char *conf = NULL, *mode = NULL;
    double vthr = 0.0;
    int opt;
    while ((opt = getopt(argc, argv, "c:m:t:")) != -1) {
        switch (opt) {
        case 'c': conf = optarg; break;
        case 'm': mode = optarg; break;
        case 't': vthr = atof(optarg); break;
        default:
            fprintf(stderr, "usage: replay [-c settings.conf] [-m mode] [-t vthr_volts] file.mdw\n");
            return 2;
        }
    }
    if (optind != argc - 1) {
        fprintf(stderr, "usage: replay [-c settings.conf] [-m mode] [-t vthr_volts] file.mdw\n");
        return 2;
    }
    char *conf_text = NULL;
    if (conf && !(conf_text = slurp(conf))) {
        fprintf(stderr, "replay: %s: %s\n", conf, strerror(errno));
        return 1;
    }
    FILE *f = fopen(argv[optind], "rb");
    if (!f) {
        fprintf(stderr, "replay: %s: %s\n", argv[optind], strerror(errno));
        return 1;
    }
    uint8_t h[20];
    if (rd(f, h, 20) || memcmp(h, "MDW1", 4) != 0 || le32(h + 4) != 1) {
        fprintf(stderr, "replay: not an MDW1 file\n");
        return 1;
    }
    uint32_t nf = le32(h + 8), ns = le32(h + 12), fs = le32(h + 16);
    if (nf < 1 || nf > MAX_FEEDERS || fs != MD_FS_HZ || ns == 0 || ns > 4000u * 600u) {
        fprintf(stderr, "replay: unsupported header (feeders %u, samples %u, fs %u)\n", nf, ns, fs);
        return 1;
    }
    feeder_hdr fh[MAX_FEEDERS];
    for (uint32_t k = 0; k < nf; k++) {
        uint8_t b[20];
        if (rd(f, b, 20))
            return 1;
        fh[k].n_nodes = b[0];
        memcpy(fh[k].node_phases, b + 1, 4);
        memcpy(fh[k].probe_missing, b + 5, 4);
        fh[k].break_phase = b[9];
        memcpy(&fh[k].t_break, b + 12, 8);
        if (fh[k].n_nodes > MD_MAX_FAREND) {
            fprintf(stderr, "replay: feeder %u has %u far-end nodes\n", k + 1, fh[k].n_nodes);
            return 1;
        }
    }
    size_t rows = (size_t)ns * nf * 8;
    int32_t *all = malloc(rows * sizeof(int32_t));
    int32_t *one = malloc((size_t)ns * 8 * sizeof(int32_t));
    if (!all || !one || rd(f, all, rows * sizeof(int32_t))) {
        fprintf(stderr, "replay: short sample block\n");
        return 1;
    }
    uint8_t nb[4];
    if (rd(f, nb, 4))
        return 1;
    uint32_t nv = le32(nb);
    md_vpres_msg *msgs = calloc(nv ? nv : 1, sizeof *msgs);
    uint8_t *mfeeder = calloc(nv ? nv : 1, 1);
    if (!msgs || !mfeeder)
        return 1;
    for (uint32_t i = 0; i < nv; i++) {
        uint8_t b[24];
        if (rd(f, b, 24)) {
            fprintf(stderr, "replay: short VPRES block\n");
            return 1;
        }
        memcpy(&msgs[i].t_ns, b, 8);
        mfeeder[i] = b[8];
        msgs[i].node = b[9];
        msgs[i].present = b[10];
        memcpy(msgs[i].rms_mv, b + 12, 12);
    }
    fclose(f);

    md_vpres_msg *mine = calloc(nv ? nv : 1, sizeof *mine);
    if (!mine)
        return 1;
    for (uint32_t k = 0; k < nf; k++) {
        md_settings s;
        md_settings_default(&s);
        if (conf_text) {
            int rc = md_settings_parse(&s, conf_text, (int)k + 1);
            if (rc != 0) {
                fprintf(stderr, "replay: %s line %d: bad setting\n", conf, -rc);
                return 1;
            }
        }
        if (mode) {
            char line[64];
            snprintf(line, sizeof line, "mode %s", mode);
            if (md_settings_parse(&s, line, (int)k + 1) != 0) {
                fprintf(stderr, "replay: unknown mode %s\n", mode);
                return 2;
            }
        }
        for (uint32_t i = 0; i < ns; i++)
            memcpy(one + (size_t)i * 8, all + ((size_t)i * nf + k) * 8, 8 * sizeof(int32_t));
        uint32_t nm = 0;
        for (uint32_t i = 0; i < nv; i++)
            if (mfeeder[i] == k + 1)
                mine[nm++] = msgs[i];
        md_farend_cfg cfg;
        memset(&cfg, 0, sizeof cfg);
        cfg.n_nodes = fh[k].n_nodes;
        for (unsigned i = 0; i < cfg.n_nodes; i++) {
            cfg.phases[i] = fh[k].node_phases[i];
            cfg.v_thr[i] = (float)vthr;
        }
        md_replay_result r;
        if (md_replay(&s, &cfg, one, ns, mine, nm, &r) != 0) {
            fprintf(stderr, "replay: engine refused feeder %u\n", k + 1);
            return 1;
        }
        printf("{\"feeder\":%u,\"t_break\":%.6f,\"break_phase\":%u,\"samples\":%llu,\"events\":%u,", k + 1,
               fh[k].t_break, fh[k].break_phase, (unsigned long long)r.samples, r.n_events);
        print_decision("trip", &r.trip);
        putchar(',');
        print_decision("first_event", &r.first_event);
        if (r.trip.trip && fh[k].t_break >= 0)
            printf(",\"decision_ms_after_break\":%.2f",
                   ((double)r.trip.sample_decision / MD_FS_HZ - fh[k].t_break) * 1000.0);
        printf("}\n");
    }
    free(all);
    free(one);
    free(msgs);
    free(mfeeder);
    free(mine);
    free(conf_text);
    return 0;
}
