/* edged: far-end voltage presence for every feeder.
 *
 * Every millisecond: read samplerd's VPRES slots, feed new messages into the
 * same tracker the replay tool uses (qnx/detect/farend.c), mark each node
 * fresh only if its last VPRES is at most 20 ms old ("unknown" is never
 * "present"), and publish the result for feederd with a heartbeat. Counts
 * messages, VPRES lost (sqNum gaps), late arrivals (> 2 periods apart) and
 * how long each node was stale. Priority 46 (ARCHITECTURE §1). No heap after init.
 *
 * Config file, one line per far-end node:
 *   F<feeder> node <n> phases <mask> vthr <volts>
 * e.g.  F1 node 0 phases 7 vthr 1468.8 */
#include "edged.h"

#include <errno.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "farend.h"
#include "feconf.h"
#include "mlog.h"
#include "rt.h"
#include "shm.h"
#include "tables.h"
#include "timeutil.h"

#define LATE_NS 8000000ull          /* two VPRES periods */

typedef struct {
    uint64_t count, msgs, lost, late, stale_events, stale_ns;
    uint32_t stnum, sqnum;
    uint64_t last_rx;
    bool was_fresh;
    bool primed;        /* seen the slot once: counts before that belong to an earlier run */
} node_stats;

_Static_assert(FECONF_MAX_NODES == MD_MAX_FAREND, "far-end node count");

typedef struct {
    unsigned n_feeders;
    feconf conf;
    md_fe_track tr[MIDAIR_MAX_FEEDERS];
    node_stats ns[MIDAIR_MAX_FEEDERS][MD_MAX_FAREND];
    midair_vpres_table *vp;
    midair_farend_table *ft;
    uint64_t fresh_ns;
    uint64_t ticks, late_ticks;
} edged_t;

static atomic_int g_stop;

static void on_sig(int s)
{
    (void)s;
    atomic_store(&g_stop, 1);
}

/* One pass: new VPRES in, ages out, publish. */
static void edged_tick(edged_t *E, uint64_t now)
{
    for (unsigned k = 0; k < E->n_feeders; k++) {
        md_fe_track *t = &E->tr[k];
        for (unsigned i = 0; i < t->fe.n_nodes; i++) {
            const midair_vpres_slot *sl = &E->vp->slot[k][i];
            midair_vpres_slot c;
            if (!mt_seq_read(&sl->seq, &c, sl, sizeof c) || !c.valid)
                continue;
            node_stats *s = &E->ns[k][i];
            if (c.count == s->count)
                continue;
            uint64_t arrived = s->primed ? c.count - s->count : 1;
            s->primed = true;
            if (s->msgs) {
                if (c.stnum == s->stnum && c.sqnum > s->sqnum + arrived)
                    s->lost += c.sqnum - s->sqnum - arrived;
                if (c.rx_ns > s->last_rx && c.rx_ns - s->last_rx > LATE_NS)
                    s->late++;
            }
            s->msgs += arrived;
            s->count = c.count;
            s->stnum = c.stnum;
            s->sqnum = c.sqnum;
            s->last_rx = c.rx_ns;
            md_fe_track_msg(t, i, c.present, c.rms_mv, c.rx_ns);
        }
        md_fe_track_tick(t, now, E->fresh_ns);
        for (unsigned i = 0; i < t->fe.n_nodes; i++) {
            node_stats *s = &E->ns[k][i];
            bool fr = t->fe.node[i].fresh;
            if (s->was_fresh && !fr)
                s->stale_events++;
            if (!fr)
                s->stale_ns += 1000000ull;
            s->was_fresh = fr;
        }
        mt_seq_begin(&E->ft->f[k].seq);
        E->ft->f[k].fe = t->fe;
        mt_seq_end(&E->ft->f[k].seq);
    }
    atomic_store_explicit(&E->ft->heartbeat_ns, now, memory_order_release);
}

static void write_stats(const edged_t *E, const char *path)
{
    FILE *f = path ? fopen(path, "w") : NULL;
    if (!f)
        return;
    fprintf(f, "{\"ticks\":%llu,\"late_ticks\":%llu,\"fresh_ms\":%llu,\"nodes\":[", (unsigned long long)E->ticks,
            (unsigned long long)E->late_ticks, (unsigned long long)(E->fresh_ns / 1000000u));
    int first = 1;
    for (unsigned k = 0; k < E->n_feeders; k++)
        for (unsigned i = 0; i < E->conf.n_nodes[k]; i++) {
            const node_stats *s = &E->ns[k][i];
            fprintf(f, "%s{\"feeder\":%u,\"node\":%u,\"msgs\":%llu,\"lost\":%llu,\"late\":%llu,\"stale_events\":%llu,"
                       "\"stale_ms\":%llu}",
                    first ? "" : ",", k + 1, i, (unsigned long long)s->msgs, (unsigned long long)s->lost,
                    (unsigned long long)s->late, (unsigned long long)s->stale_events,
                    (unsigned long long)(s->stale_ns / 1000000u));
            first = 0;
        }
    fprintf(f, "]}\n");
    fclose(f);
}

static int selftest(void)
{
    static edged_t E;
    static midair_vpres_table vp;
    static midair_farend_table ft;
    memset(&E, 0, sizeof E);
    memset(&vp, 0, sizeof vp);
    memset(&ft, 0, sizeof ft);
    E.vp = &vp;
    E.ft = &ft;
    E.fresh_ns = 20000000ull;
    E.n_feeders = 1;
    E.conf.n_nodes[0] = 1;
    uint8_t ph = 7;
    float thr = 100.0f;
    md_fe_track_init(&E.tr[0], 1, &ph, &thr);
    int fails = 0;
    uint64_t t = 1000000000ull;
    edged_tick(&E, t);
    fails += ft.f[0].fe.node[0].fresh;                       /* never heard: not fresh */
    midair_vpres_slot *s = &vp.slot[0][0];
    s->present = 7;
    s->valid = 1;
    s->rx_ns = t;
    s->count = 1;
    edged_tick(&E, t + 1000000ull);
    fails += !ft.f[0].fe.node[0].fresh || ft.f[0].fe.node[0].present != 7;
    edged_tick(&E, t + 21000000ull);
    fails += ft.f[0].fe.node[0].fresh;                       /* 21 ms old: unknown, never present */
    fails += E.ns[0][0].stale_events != 1;
    s->count = 41;                                            /* table left by an earlier run */
    s->sqnum = 9;
    s->rx_ns = t + 30000000ull;
    edged_tick(&E, t + 31000000ull);
    fails += E.ns[0][0].msgs != 41 || E.ns[0][0].lost != 0;   /* 40 more after the first, none lost */
    static edged_t E2;
    memcpy(&E2, &E, sizeof E2);
    memset(E2.ns, 0, sizeof E2.ns);                           /* restarted edged on the same table */
    edged_tick(&E2, t + 32000000ull);
    fails += E2.ns[0][0].msgs != 1;
    printf("edged selftest: %s\n", fails ? "FAIL" : "pass");
    return fails ? 1 : 0;
}

int edged_main(int argc, char **argv)
{
    mlog_init("edged");
    static edged_t E;
    memset(&E, 0, sizeof E);
    const char *conf = NULL, *stats = NULL;
    double duration = 0, fresh_ms = 20.0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--selftest"))
            return selftest();
        if (!strcmp(argv[i], "--conf") && i + 1 < argc)
            conf = argv[++i];
        else if (!strcmp(argv[i], "--stats") && i + 1 < argc)
            stats = argv[++i];
        else if (!strcmp(argv[i], "--fresh-ms") && i + 1 < argc)
            fresh_ms = atof(argv[++i]);
        else if (!strcmp(argv[i], "--duration") && i + 1 < argc)
            duration = atof(argv[++i]);
        else {
            fprintf(stderr, "usage: edged --conf FILE [--fresh-ms 20] [--stats FILE] [--duration S] | --selftest\n");
            return 2;
        }
    }
    if (!conf) {
        mlog(MLOG_ERR, "--conf is required (one line per far-end node)");
        return 2;
    }
    int bad_line = 0;
    int r = feconf_load(&E.conf, conf, &bad_line);
    if (r != 0) {
        if (r == -1)
            mlog(MLOG_ERR, "%s: %s", conf, strerror(errno));
        else
            mlog(MLOG_ERR, "%s: bad line %d (want: F<feeder> node <n> phases <1..7> vthr <volts>)", conf,
                    bad_line);
        return 2;
    }
    E.n_feeders = E.conf.n_feeders;
    E.fresh_ns = (uint64_t)(fresh_ms * 1e6);
    for (unsigned k = 0; k < E.n_feeders; k++)
        md_fe_track_init(&E.tr[k], E.conf.n_nodes[k], E.conf.phases[k], E.conf.vthr[k]);
    E.vp = midair_shm_map("vpres", sizeof(midair_vpres_table), 1);
    E.ft = midair_shm_map("farend", sizeof(midair_farend_table), 1);
    if (!E.vp || !E.ft) {
        mlog(MLOG_ERR, "shared memory: %s", strerror(errno));
        return 1;
    }
    E.ft->magic = MIDAIR_TABLE_MAGIC;
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    rt_result rr = rt_setup(RT_PRIO_EDGED, RT_CORES_PROTECTION);
    char d[96];
    mlog(MLOG_INFO, "%u feeders, fresh %.0f ms, %s", E.n_feeders, fresh_ms, rt_describe(&rr, d, sizeof d));
    struct timespec next;
    clock_gettime(CLOCK_MONOTONIC, &next);
    uint64_t t0 = mt_now_ns();
    while (!atomic_load(&g_stop)) {
        uint64_t now = mt_now_ns();
        edged_tick(&E, now);
        E.ticks++;
        if (duration > 0 && (double)(now - t0) / 1e9 >= duration)
            break;
        mt_ts_add_ns(&next, 1000000);
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        if (mt_ts_diff_ns(&ts, &next) > 0) {
            E.late_ticks++;
            next = ts;
        } else {
            while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL) == EINTR && !atomic_load(&g_stop)) {
            }
        }
    }
    write_stats(&E, stats);
    return 0;
}
