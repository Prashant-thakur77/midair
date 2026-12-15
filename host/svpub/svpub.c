/* svpub: the simulated process bus for MIDAIR's sim mode.
 *
 * Plays an .mdw wave file (host/sim/render.py) as IEC 61850-9-2LE sampled
 * values for up to 8 feeders, one frame per feeder every 250 us on an absolute
 * clock, and plays the far-end nodes' VPRES GOOSE messages at their recorded
 * times. It also stands in for the station box: it subscribes to the relay's
 * GOOSE TRIP and PROBE datasets, opens a feeder's breaker a fixed opening time
 * after a trip bit arrives (the feeder then goes dead: currents zero, far-end
 * phases absent), answers line-check probes from the feeder model, and
 * publishes BKR. Every trip receipt and breaker movement is logged against the
 * file's own sample clock, independently of the relay.
 *
 * Usage: svpub <iface> <file.mdw> [--breaker-ms N] [--log file.jsonl] [--loop]
 *              [--duration s] [--stats file.json] [--start-closed] [--broken]
 *   Every breaker starts open, as the station box firmware powers up, and
 *   closes only on a close permit with no trip bit.
 *   --start-closed  the feeder is already in service: play a fault onto it
 *   --broken      the wire is already broken: probes answer as after t_break
 *                 from the first sample. Once a lap passes t_break the break
 *                 stays, on every later lap too.
 */
#include <errno.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "goose.h"
#include "rawsock.h"
#include "sv.h"
#include "timeutil.h"

#define MAXF 8
#define PROBE_MS 200

typedef struct {
    uint8_t n_nodes;
    uint8_t node_phases[4];
    uint8_t probe_missing[4];
    uint8_t break_phase;
    double t_break;
} mdw_feeder;

typedef struct {
    uint64_t t_ns;
    uint8_t feeder, node, present;
    int32_t rms[3];
} mdw_vpres;

typedef struct {
    uint32_t n_feeders, n_samples, fs;
    mdw_feeder feeder[MAXF];
    int32_t *samples; /* n_samples x n_feeders x 8 */
    uint32_t n_vpres;
    mdw_vpres *vpres;
} mdw;

static volatile sig_atomic_t stop_flag;
static void on_sig(int s)
{
    (void)s;
    stop_flag = 1;
}

static int rd(FILE *f, void *p, size_t n)
{
    return fread(p, 1, n, f) == n ? 0 : -1;
}

static int load_mdw(const char *path, mdw *m)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        return -1;
    }
    char magic[4];
    uint32_t hdr[4];
    if (rd(f, magic, 4) || memcmp(magic, "MDW1", 4) || rd(f, hdr, sizeof hdr) || hdr[0] != 1 || hdr[1] < 1 ||
        hdr[1] > MAXF) {
        fprintf(stderr, "%s: not an MDW1 file\n", path);
        fclose(f);
        return -1;
    }
    m->n_feeders = hdr[1];
    m->n_samples = hdr[2];
    m->fs = hdr[3];
    for (uint32_t k = 0; k < m->n_feeders; k++) {
        uint8_t b[12];
        double tb;
        if (rd(f, b, 12) || rd(f, &tb, 8)) {
            fclose(f);
            return -1;
        }
        m->feeder[k].n_nodes = b[0];
        memcpy(m->feeder[k].node_phases, b + 1, 4);
        memcpy(m->feeder[k].probe_missing, b + 5, 4);
        m->feeder[k].break_phase = b[9];
        m->feeder[k].t_break = tb;
    }
    size_t ns = (size_t)m->n_samples * m->n_feeders * 8;
    m->samples = malloc(ns * sizeof(int32_t));
    if (!m->samples || rd(f, m->samples, ns * sizeof(int32_t)) || rd(f, &m->n_vpres, 4)) {
        fclose(f);
        return -1;
    }
    m->vpres = calloc(m->n_vpres ? m->n_vpres : 1, sizeof(mdw_vpres));
    for (uint32_t i = 0; i < m->n_vpres; i++) {
        uint8_t b[24];
        if (rd(f, b, 24)) {
            fclose(f);
            return -1;
        }
        memcpy(&m->vpres[i].t_ns, b, 8);
        m->vpres[i].feeder = b[8];
        m->vpres[i].node = b[9];
        m->vpres[i].present = b[10];
        memcpy(m->vpres[i].rms, b + 12, 12);
    }
    fclose(f);
    return 0;
}

typedef struct {
    bool closed;
    bool trip_seen;          /* trip bit currently set */
    int64_t open_at;         /* sample index when contacts part, -1 none */
    int64_t probe_until;     /* sample index, -1 none */
    uint8_t vpres_last[4];
    bool broken;             /* the wire has broken (latched) */
} bkr_state;

static rawsock rs;
static FILE *evlog;
static uint64_t t_start_ns;

static void logev(const char *ev, int feeder, int64_t sample, const mdw *m, const char *extra)
{
    if (!evlog) {
        return;
    }
    double t = (double)sample / m->fs;
    double tb = m->feeder[feeder - 1].t_break;
    fprintf(evlog, "{\"ev\":\"%s\",\"feeder\":%d,\"sample\":%lld,\"t_s\":%.6f,\"wall_ns\":%llu", ev, feeder,
            (long long)sample, t, (unsigned long long)(mt_now_ns() - t_start_ns));
    if (tb >= 0) {
        fprintf(evlog, ",\"ms_after_break\":%.3f", (t - tb) * 1000.0);
    }
    if (extra) {
        fprintf(evlog, ",%s", extra);
    }
    fprintf(evlog, "}\n");
    fflush(evlog);
}

/* GOOSE sequence per far-end node, as the node firmware keeps it: stNum+1 and sqNum 0 when the
 * present bits change, sqNum+1 on every other message, so edged can count lost messages. */
#define VP_FEEDERS 8
#define VP_NODES 4
static struct {
    uint32_t stnum, sqnum;
    uint8_t present;
    bool seen;
} vpseq[VP_FEEDERS + 1][VP_NODES + 1];

static void send_vpres(int feeder, int node, uint8_t present, const int32_t rms[3])
{
    goose_frame g;
    memset(&g, 0, sizeof g);
    if (feeder >= 0 && feeder <= VP_FEEDERS && node >= 0 && node <= VP_NODES) {
        __typeof__(vpseq[0][0]) *q = &vpseq[feeder][node];
        if (!q->seen || q->present != present) {
            q->stnum++;
            q->sqnum = 0;
            q->present = present;
            q->seen = true;
        }
        g.stnum = q->stnum;
        g.sqnum = q->sqnum++;
    }
    goose_mac((uint8_t)(0x10 + feeder), g.hdr.dst);
    memcpy(g.hdr.src, rs.mac, 6);
    g.hdr.appid = GOOSE_APPID_VPRES(feeder, node);
    snprintf(g.gocbref, sizeof g.gocbref, "MIDAIRFarEnd%d_%d/LLN0$GO$gcbVpres", feeder, node);
    snprintf(g.datset, sizeof g.datset, "MIDAIRFarEnd%d_%d/LLN0$VPRES", feeder, node);
    snprintf(g.goid, sizeof g.goid, "VPRES");
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    goose_utc_from_ns((uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec, g.t);
    g.tal_ms = 20;
    g.confrev = 1;
    ds_vpres v = { present, { rms[0], rms[1], rms[2] } };
    ds_vpres_put(&g, &v);
    uint8_t buf[SV_FRAME_MAX];
    int n = goose_encode(&g, buf, sizeof buf);
    if (n > 0) {
        rawsock_send(&rs, buf, (size_t)n);
    }
}

static void send_bkr(goose_retx *rx, uint8_t closed_bits, uint64_t now)
{
    goose_frame g;
    memset(&g, 0, sizeof g);
    goose_mac(0x02, g.hdr.dst);
    memcpy(g.hdr.src, rs.mac, 6);
    g.hdr.appid = GOOSE_APPID_BKR;
    snprintf(g.gocbref, sizeof g.gocbref, "MIDAIRBreaker/LLN0$GO$gcbBkr");
    snprintf(g.datset, sizeof g.datset, "MIDAIRBreaker/LLN0$BKR");
    snprintf(g.goid, sizeof g.goid, "BKR");
    goose_utc_from_ns(now, g.t);
    g.confrev = 1;
    ds_bkr b = { closed_bits, true };
    ds_bkr_put(&g, &b);
    goose_retx_sent(rx, &g, now);
    uint8_t buf[SV_FRAME_MAX];
    int n = goose_encode(&g, buf, sizeof buf);
    if (n > 0) {
        rawsock_send(&rs, buf, (size_t)n);
    }
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: svpub <iface> <file.mdw> [--breaker-ms N] [--log f] [--loop] [--duration s] [--stats f]"
                        " [--start-closed] [--broken]\n");
        return 2;
    }
    double breaker_ms = 60.0, duration = 0;
    bool loop = false, start_closed = false, broken = false;
    const char *stats_path = NULL;
    for (int i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "--breaker-ms") && i + 1 < argc) {
            breaker_ms = atof(argv[++i]);
        } else if (!strcmp(argv[i], "--log") && i + 1 < argc) {
            evlog = fopen(argv[++i], "w");
        } else if (!strcmp(argv[i], "--loop")) {
            loop = true;
        } else if (!strcmp(argv[i], "--duration") && i + 1 < argc) {
            duration = atof(argv[++i]);
        } else if (!strcmp(argv[i], "--stats") && i + 1 < argc) {
            stats_path = argv[++i];
        } else if (!strcmp(argv[i], "--start-closed")) {
            start_closed = true;
        } else if (!strcmp(argv[i], "--broken")) {
            broken = true;
        } else {
            fprintf(stderr, "svpub: unknown option %s\n", argv[i]);
            return 2;
        }
    }
    mdw m;
    memset(&m, 0, sizeof m);
    if (load_mdw(argv[2], &m) < 0) {
        return 1;
    }
    if (rawsock_open(&rs, argv[1], 1) < 0) {
        return 1;
    }
    /* the station box hears the relay, not copies of what leaves its own port */
    if (rawsock_ignore_outgoing(&rs) < 0) {
        fprintf(stderr, "svpub: PACKET_IGNORE_OUTGOING unavailable: own frames are filtered in software\n");
    }
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);

    bkr_state bk[MAXF];
    for (int k = 0; k < MAXF; k++) {
        memset(&bk[k], 0, sizeof bk[k]);
        bk[k].closed = start_closed;
        bk[k].broken = broken;
        bk[k].open_at = -1;
        bk[k].probe_until = -1;
    }
    goose_retx bkr_rx;
    t_start_ns = mt_now_ns();
    goose_retx_init(&bkr_rx, 1000, t_start_ns);

    sv_frame f;
    memset(&f, 0, sizeof f);
    memcpy(f.hdr.src, rs.mac, 6);
    f.n_asdu = 1;
    f.asdu[0].confrev = 1;
    f.asdu[0].smpsynch = 1;
    uint8_t buf[SV_FRAME_MAX];
    uint8_t rx[2048];
    goose_frame g;

    struct timespec next;
    clock_gettime(CLOCK_MONOTONIC, &next);
    uint64_t sent = 0, late = 0, max_late_ns = 0, ticks = 0;
    uint32_t vi = 0;
    int64_t s = 0;
    uint64_t lap = 0;
    const uint64_t tick_ns = 1000000000ull / m.fs;
    int64_t node_period = (int64_t)m.fs * 4 / 1000; /* 4 ms */

    while (!stop_flag) {
        if (s >= (int64_t)m.n_samples) {
            if (!loop) {
                break;
            }
            s = 0;
            vi = 0;
            lap++;
        }
        if (duration > 0 && (double)(mt_now_ns() - t_start_ns) / 1e9 >= duration) {
            break;
        }
        uint8_t closed_bits = 0;
        for (uint32_t k = 0; k < m.n_feeders; k++) {
            bkr_state *b = &bk[k];
            if (m.feeder[k].t_break >= 0 && (double)s / m.fs >= m.feeder[k].t_break)
                b->broken = true;
            if (b->open_at >= 0 && s + (int64_t)lap * m.n_samples >= b->open_at && b->closed) {
                b->closed = false;
                b->open_at = -1;
                logev("breaker_open", (int)k + 1, s, &m, NULL);
                goose_retx_change(&bkr_rx, mt_now_ns());
            }
            if (b->closed) {
                closed_bits |= (uint8_t)(1u << k);
            }
            const int32_t *src = &m.samples[((size_t)s * m.n_feeders + k) * 8];
            int32_t v[8];
            uint32_t q[8] = { 0, 0, 0, SV_Q_TEST, 0, 0, 0, SV_Q_TEST };
            memcpy(v, src, sizeof v);
            if (!b->closed) {
                v[0] = v[1] = v[2] = 0;   /* feeder dead: no current through the breaker */
                v[3] = 0;                 /* nothing energised reaches the ground */
            }
            sv_feeder_mac((uint8_t)(k + 1), f.hdr.dst);
            f.hdr.appid = (uint16_t)(SV_APPID_BASE + k + 1);
            snprintf(f.asdu[0].svid, sizeof f.asdu[0].svid, "MIDAIR_F%u", k + 1);
            /* a merging unit counts on across a loop of the file: smpCnt never jumps */
            f.asdu[0].smpcnt = (uint16_t)(((uint64_t)lap * (uint64_t)m.n_samples + (uint64_t)s) % 4000u);
            sv_pack_92le(&f.asdu[0], v, q);
            int n = sv_encode(&f, buf, sizeof buf);
            if (n > 0 && rawsock_send(&rs, buf, (size_t)n) == 0) {
                sent++;
            }
            /* far-end nodes of a dead or probed feeder */
            if (!b->closed && (s % node_period) == 0) {
                bool probing = b->probe_until >= 0 && s < b->probe_until;
                for (int nd = 0; nd < m.feeder[k].n_nodes; nd++) {
                    uint8_t pres = 0;
                    if (probing) {
                        pres = m.feeder[k].node_phases[nd];
                        if (b->broken && m.feeder[k].probe_missing[nd] && m.feeder[k].break_phase) {
                            /* only the broken phase fails to reach this node */
                            pres &= (uint8_t)~(1u << (m.feeder[k].break_phase - 1));
                        }
                    }
                    int32_t rms[3] = { 0, 0, 0 };
                    send_vpres((int)k + 1, nd, pres, rms);
                }
                if (probing == false && b->probe_until >= 0) {
                    logev("probe_end", (int)k + 1, s, &m, NULL);
                    b->probe_until = -1;
                }
            }
        }
        /* recorded VPRES of live feeders */
        uint64_t t_ns = (uint64_t)s * tick_ns;
        while (vi < m.n_vpres && m.vpres[vi].t_ns <= t_ns) {
            const mdw_vpres *vp = &m.vpres[vi++];
            if (vp->feeder >= 1 && vp->feeder <= m.n_feeders && bk[vp->feeder - 1].closed) {
                send_vpres(vp->feeder, vp->node, vp->present, vp->rms);
            }
        }
        uint64_t now = mt_now_ns();
        if (goose_retx_due(&bkr_rx, now)) {
            send_bkr(&bkr_rx, closed_bits, now);
        }
        /* relay commands */
        int r;
        while ((r = rawsock_recv(&rs, rx, sizeof rx, 0)) > 0) {
            if (goose_decode(rx, (size_t)r, &g) != GOOSE_OK) {
                continue;
            }
            if (g.hdr.appid == GOOSE_APPID_TRIP) {
                ds_trip t;
                if (ds_trip_get(&g, &t) != GOOSE_OK) {
                    continue;
                }
                for (uint32_t k = 0; k < m.n_feeders; k++) {
                    bool trip = (t.trip >> k) & 1u;
                    bool permit = (t.close_permit >> k) & 1u;
                    if (trip && !bk[k].trip_seen) {
                        bk[k].trip_seen = true;
                        if (bk[k].closed && bk[k].open_at < 0) {
                            bk[k].open_at = s + (int64_t)lap * m.n_samples + (int64_t)(breaker_ms * m.fs / 1000.0);
                        }
                        char ex[64];
                        snprintf(ex, sizeof ex, "\"stnum\":%u", g.stnum);
                        logev("trip_rx", (int)k + 1, s, &m, ex);
                    } else if (!trip && bk[k].trip_seen) {
                        bk[k].trip_seen = false;
                    }
                    if (!trip && permit && !bk[k].closed) {
                        bk[k].closed = true;
                        logev("breaker_close", (int)k + 1, s, &m, NULL);
                        goose_retx_change(&bkr_rx, mt_now_ns());
                    }
                }
            } else if (g.hdr.appid == GOOSE_APPID_PROBE) {
                ds_probe p;
                if (ds_probe_get(&g, &p) != GOOSE_OK) {
                    continue;
                }
                for (uint32_t k = 0; k < m.n_feeders; k++) {
                    if (((p.probe >> k) & 1u) && !bk[k].closed && bk[k].probe_until < 0) {
                        bk[k].probe_until = s + (int64_t)PROBE_MS * m.fs / 1000;
                        logev("probe_start", (int)k + 1, s, &m, NULL);
                    }
                }
            }
        }
        s++;
        ticks++;
        mt_ts_add_ns(&next, tick_ns);
        struct timespec nowts;
        clock_gettime(CLOCK_MONOTONIC, &nowts);
        int64_t behind = mt_ts_diff_ns(&nowts, &next);
        if (behind > 0) {
            late++;
            if ((uint64_t)behind > max_late_ns) {
                max_late_ns = (uint64_t)behind;
            }
        } else {
            while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL) == EINTR && !stop_flag) {
            }
        }
    }
    double el = (double)(mt_now_ns() - t_start_ns) / 1e9;
    fprintf(stderr, "svpub: %llu SV frames, %llu ticks in %.2f s, %llu late ticks (max %.3f ms)\n",
            (unsigned long long)sent, (unsigned long long)ticks, el, (unsigned long long)late, max_late_ns / 1e6);
    if (stats_path) {
        FILE *sf = fopen(stats_path, "w");
        if (sf) {
            fprintf(sf, "{\"sv_frames\":%llu,\"ticks\":%llu,\"seconds\":%.3f,\"late_ticks\":%llu,\"max_late_ms\":%.3f}\n",
                    (unsigned long long)sent, (unsigned long long)ticks, el, (unsigned long long)late, max_late_ns / 1e6);
            fclose(sf);
        }
    }
    if (evlog) {
        fclose(evlog);
    }
    return 0;
}
