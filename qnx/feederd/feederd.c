/* feederd: the relay brain for one feeder.
 *
 * Reads its feeder's samples from the shared-memory ring when samplerd
 * pulses, runs the detection engine (qnx/detect, the same code as the host
 * replay), reads the far-end table edged keeps, publishes a status block,
 * and on a trip decision sends TRIP to lockoutd and waits for its reply.
 * One process per feeder, priority 50 (ARCHITECTURE §1). All memory is allocated
 * at start-up. */
#include "feederd.h"

#include <errno.h>
#include <math.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "bkr.h"
#include "crc32.h"
#include "feeder.h"
#include "ipc.h"
#include "ring.h"
#include "mlog.h"
#include "rt.h"
#include "settings.h"
#include "shm.h"
#include "tables.h"
#include "timeutil.h"

_Static_assert(sizeof(((midair_status *)0)->features) == sizeof(float) * MD_NFEAT,
               "status features and the engine's feature vector differ in length");

#define BATCH 256
#define EDGED_STALE_NS 50000000ull      /* edged silent for 50 ms: treat every node as stale */
#define DEADLINE_NS 1000000ull          /* a sample processed more than 1 ms after arrival is late */
#define BKR_FRESH_NS 3000000000ull      /* breaker IED report older than 3 s: unknown, stay armed */
#define HOLD_MAX_GAP 8u                 /* bridge gaps up to 8 samples by holding the last values */

struct feederd_ctx {
    int feeder;
    md_settings s;
    md_feeder eng;
    midair_ring *ring;
    midair_ring_reader rd;
    uint64_t ring_gen;
    midair_farend_table *fe_tab;
    midair_bkr_table *bk_tab;
    midair_status *st;
    ipc_server *srv;
    bkr_conn *bkr;
    uint64_t next_bkr_try_ns;
    /* a trip lockoutd did not receive (it was restarting): resent until it answers */
    bool trip_pending;
    midair_trip_msg pend;
    uint64_t pend_since_ns, next_pend_try_ns;
    md_farend fe;
    int32_t last_x[MD_NCH];
    uint64_t samples, lost, deadline_miss, max_lat_ns, blind_resets, trips_sent, trips_refused;
    uint32_t evidence_seq;
    uint64_t cur_ring_pos;          /* ring index of the sample being processed */
    uint64_t trip_ring_pos, trip_cycles, event_ring_pos;
    uint32_t trip_seq, settings_crc, seen_events;
    float feat_verdict[MD_NFEAT];   /* features at the last verdict (event close or trip), for the labeller */
    bool feat_valid;
    int print_phasors;
    int was_open;
    atomic_int *stop;
    midair_sample buf[BATCH];
};

static atomic_int g_stop;

static void on_sig(int s)
{
    (void)s;
    atomic_store(&g_stop, 1);
}

void feederd_stop(void)
{
    atomic_store(&g_stop, 1);
}

static uint64_t rx_to_ns(uint64_t rx)
{
#if defined(__QNX__)
    return mt_cycles_to_ns(rx);
#else
    return rx;
#endif
}

static uint64_t rx_now(void)
{
#if defined(__QNX__)
    return mt_cycles_to_ns(mt_cycles());
#else
    return mt_now_ns();
#endif
}

static void read_farend(struct feederd_ctx *c)
{
    memset(&c->fe, 0, sizeof c->fe);
    if (!c->fe_tab || c->fe_tab->magic != MIDAIR_TABLE_MAGIC)
        return;
    uint64_t hb = atomic_load_explicit(&c->fe_tab->heartbeat_ns, memory_order_acquire);
    md_farend tmp;
    if (!mt_seq_read(&c->fe_tab->f[c->feeder - 1].seq, &tmp, &c->fe_tab->f[c->feeder - 1].fe, sizeof tmp))
        return;
    c->fe = tmp;
    uint64_t now = mt_now_ns();
    if (now > hb && now - hb > EDGED_STALE_NS)      /* edged may publish after our clock read */
        for (unsigned i = 0; i < MD_MAX_FAREND; i++)
            c->fe.node[i].fresh = false;
}

static void publish(struct feederd_ctx *c)
{
    midair_status *st = c->st;
    const md_feeder *f = &c->eng;
    mt_seq_begin(&st->seq);
    st->state = (uint32_t)f->state;
    st->heartbeat_ns = mt_now_ns();
    st->samples = c->samples;
    st->lost_samples = c->lost;
    st->deadline_misses = c->deadline_miss;
    st->max_latency_ns = c->max_lat_ns;
    for (int p = 0; p < 3; p++) {
        st->i_rms[p] = (float)md_abs(f->ph[MD_IA + p]);
        st->v_rms[p] = (float)md_abs(f->ph[MD_VA + p]);
        st->i_ang[p] = (float)(atan2(f->ph[MD_IA + p].im, f->ph[MD_IA + p].re) * 57.29577951308232);
        st->v_ang[p] = (float)(atan2(f->ph[MD_VA + p].im, f->ph[MD_VA + p].re) * 57.29577951308232);
    }
    st->i0 = (float)md_abs(f->i0);
    st->i1 = (float)md_abs(f->i1);
    st->i2 = (float)md_abs(f->i2);
    st->mode = (uint8_t)c->s.mode;
    st->farend_nodes = c->fe.n_nodes;
    uint8_t fresh = 0;
    for (unsigned i = 0; i < c->fe.n_nodes && i < MD_MAX_FAREND; i++)
        fresh |= (uint8_t)(c->fe.node[i].fresh ? 1u << i : 0u);
    st->farend_fresh = fresh;
    st->n_events = f->n_events;
    st->last_event = f->last_event;
    st->trip = f->trip;
    st->evidence_id = c->evidence_seq;
    if (c->feat_valid)
        memcpy(st->features, c->feat_verdict, sizeof st->features);
    st->trip_seq = c->trip_seq;
    st->settings_crc = c->settings_crc;
    st->trip_ring_pos = c->trip_ring_pos;
    st->trip_cycles = c->trip_cycles;
    st->event_ring_pos = c->event_ring_pos;
    st->ring_gen = c->ring_gen;
    mt_seq_end(&st->seq);
}

#define TRIP_RETRY_NS 5000000ull       /* resend an undelivered trip every 5 ms */

/* One delivery attempt, reconnecting once if the old connection is dead. */
static int deliver_trip(struct feederd_ctx *c, const midair_trip_msg *m)
{
    int rc = IPC_ERR_LINK;
    for (int attempt = 0; attempt < 2 && rc == IPC_ERR_LINK; attempt++) {
        if (!c->bkr)
            c->bkr = bkr_open(c->feeder, MIDAIR_ROLE_FEEDER);
        if (c->bkr) {
            midair_reply r;
            rc = bkr_cmd(c->bkr, BKR_CMD_TRIP, m, sizeof *m, &r, sizeof r);
            if (rc == IPC_ERR_LINK) {
                bkr_close(c->bkr);
                c->bkr = NULL;
            }
        }
    }
    return rc;
}

/* Called every loop: an undelivered trip is never dropped. */
static void resend_trip(struct feederd_ctx *c, uint64_t now)
{
    if (!c->trip_pending || now < c->next_pend_try_ns)
        return;
    c->next_pend_try_ns = now + TRIP_RETRY_NS;
    int rc = deliver_trip(c, &c->pend);
    if (rc == IPC_ERR_LINK)
        return;
    c->trip_pending = false;
    if (rc >= 0)
        c->trips_sent++;
    else
        c->trips_refused++;
    printf("{\"event\":\"trip_resent\",\"feeder\":%d,\"lockoutd\":%d,\"held_ms\":%.1f,\"evidence_id\":%u}\n", c->feeder,
           rc, (double)(now - c->pend_since_ns) / 1e6, c->pend.evidence_id);
    fflush(stdout);
}

static void send_trip(struct feederd_ctx *c)
{
    const md_decision *d = &c->eng.trip;
    midair_trip_msg m;
    memset(&m, 0, sizeof m);
    m.feeder = (uint8_t)c->feeder;
    m.phases = d->phases;
    m.cause = (uint16_t)d->cause;
    m.path = d->path;
    m.sample_event = d->sample_event;
    m.sample_decision = d->sample_decision;
    m.cycles_decision = mt_cycles();
    m.evidence_id = ++c->evidence_seq;
    m.span_hint = -1;
    uint64_t t0 = mt_now_ns();
    int rc = deliver_trip(c, &m);
    if (rc == IPC_ERR_LINK) {
        c->trip_pending = true;         /* lockoutd unreachable: hold it, resend from the loop */
        c->pend = m;
        c->pend_since_ns = t0;
        c->next_pend_try_ns = t0 + TRIP_RETRY_NS;
    } else if (rc >= 0)
        c->trips_sent++;
    else
        c->trips_refused++;
    printf("{\"event\":\"trip\",\"feeder\":%d,\"cause\":\"%s\",\"phases\":%u,\"sample_event\":%llu,"
           "\"sample_decision\":%llu,\"path\":%u,\"margin\":%.4f,\"lockoutd\":%d,\"ack_us\":%.1f}\n",
           c->feeder, md_cause_name(d->cause), d->phases, (unsigned long long)d->sample_event,
           (unsigned long long)d->sample_decision, d->path, (double)d->margin, rc,
           (double)(mt_now_ns() - t0) / 1000.0);
    fflush(stdout);
}

/* Hash of the settings in force: CRC-32 over "name=value\n" for every field,
 * so the same settings give the same hash however the file was written. */
static uint32_t settings_crc(const md_settings *s)
{
    uint32_t crc = 0;
    const char *name;
    for (unsigned i = 0; (name = md_settings_name(i)) != NULL; i++) {
        double v = 0;
        char line[96];
        md_settings_get(s, name, &v);
        int n = snprintf(line, sizeof line, "%s=%.9g\n", name, v);
        if (n > 0)
            crc = crc32_update(crc, line, (size_t)n < sizeof line ? (size_t)n : sizeof line - 1);
    }
    return crc;
}

static void step_sample(struct feederd_ctx *c, const int32_t row8[8])
{
    int32_t x[MD_NCH];
    md_phase_channels(row8, x);
    memcpy(c->last_x, x, sizeof x);
    if ((c->eng.n & 3u) == 3u)
        read_farend(c);     /* once per millisecond, just before the protection tick */
    if (md_feeder_sample(&c->eng, x, c->fe.n_nodes ? &c->fe : NULL)) {
        c->trip_ring_pos = c->cur_ring_pos;
        c->trip_cycles = mt_cycles();
        c->trip_seq++;
        send_trip(c);
        md_features(&c->eng, c->feat_verdict);
        c->feat_valid = true;
    }
    if (c->eng.n_events != c->seen_events) {
        c->seen_events = c->eng.n_events;
        c->event_ring_pos = c->cur_ring_pos;
        if (!c->eng.trip.trip) {
            md_features(&c->eng, c->feat_verdict);
            c->feat_valid = true;
        }
    }
}

/* The breaker IED's last report. Open and fresh: hold detection off (a dead
 * feeder has nothing to protect, and the pre-close probe must not look like a
 * break). Closed again: re-arm. Stale or never heard: stay armed. */
static void check_breaker(struct feederd_ctx *c)
{
    if (!c->bk_tab || c->bk_tab->magic != MIDAIR_TABLE_MAGIC)
        return;
    __typeof__(c->bk_tab->b[0]) b;
    if (!mt_seq_read(&c->bk_tab->b[c->feeder - 1].seq, &b, &c->bk_tab->b[c->feeder - 1], sizeof b) || !b.valid)
        return;
    uint64_t now = mt_now_ns();
    bool fresh = !(now > b.rx_ns && now - b.rx_ns > BKR_FRESH_NS);
    if (!b.closed && fresh) {
        c->was_open = 1;
        md_feeder_disarm(&c->eng);
    } else if (b.closed && c->was_open && (c->eng.state == MD_ST_TRIPPED || c->eng.state == MD_ST_OPEN)) {
        md_feeder_rearm(&c->eng);   /* the breaker closed again */
        c->was_open = 0;
    } else if (!fresh && c->eng.state == MD_ST_OPEN) {
        md_feeder_rearm(&c->eng);   /* lost the breaker IED: protect as if closed */
    }
}

static void drain(struct feederd_ctx *c)
{
    uint64_t gen = atomic_load_explicit(&c->ring->writer_gen, memory_order_acquire);
    if (gen != c->ring_gen) {
        midair_ring_reader_init(&c->rd, c->ring);
        c->ring_gen = gen;
    }
    for (;;) {
        unsigned n = midair_ring_get(&c->rd, c->ring, c->buf, BATCH);
        if (!n)
            break;
        for (unsigned i = 0; i < n; i++) {
            const midair_sample *s = &c->buf[i];
            c->cur_ring_pos = c->rd.tail - n + i;
            if (s->gap) {
                c->lost += s->gap;
                if (s->gap <= HOLD_MAX_GAP) {
                    int32_t row[8] = { c->last_x[0], c->last_x[1], c->last_x[2], 0,
                                       c->last_x[3], c->last_x[4], c->last_x[5], 0 };
                    for (uint32_t g = 0; g < s->gap; g++)
                        step_sample(c, row);
                } else {
                    md_feeder_init(&c->eng, &c->s);   /* too much missing: start again, blind until warm */
                    c->blind_resets++;
                }
            }
            step_sample(c, s->v);
            c->samples++;
            uint64_t lat = rx_now() - rx_to_ns(s->rx_cycles);
            if (lat > c->max_lat_ns)
                c->max_lat_ns = lat;
            if (lat > DEADLINE_NS)
                c->deadline_miss++;
        }
        if (c->rd.overrun) {
            c->lost += c->rd.overrun;
            c->rd.overrun = 0;
        }
    }
}

static int selftest(void)
{
    /* a balanced load, then phase A opens; far end loses A: the engine must
     * decide a far-end break within 40 ms, through the same step path. */
    static struct feederd_ctx c;
    memset(&c, 0, sizeof c);
    c.feeder = 1;
    md_settings_default(&c.s);
    md_feeder_init(&c.eng, &c.s);
    c.fe.n_nodes = 1;
    c.fe.node[0].phases = MD_PH_ALL;
    c.fe.node[0].fresh = true;
    c.fe.node[0].present = MD_PH_ALL;
    c.fe.node[0].v_thr = 1440.0f;
    int tripped = 0;
    uint64_t dec = 0;
    for (int n = 0; n < 4000 && !tripped; n++) {
        double t = n / 4000.0;
        int32_t row[8] = { 0 };
        for (int p = 0; p < 3; p++) {
            double th = 2 * 3.14159265358979 * 50 * t - p * 2.0943951023931953;
            double irms = (p == 0 && n >= 2000) ? 0.0 : 100.0;
            row[p] = (int32_t)lround(1.41421356 * irms * cos(th) * 1000.0);
            row[4 + p] = (int32_t)lround(1.41421356 * 2400.0 * cos(th) * 100.0);
        }
        if (n >= 2060)
            c.fe.node[0].present = MD_PH_B | MD_PH_C;
        int32_t x[MD_NCH];
        md_phase_channels(row, x);
        if (md_feeder_sample(&c.eng, x, &c.fe)) {
            tripped = 1;
            dec = c.eng.trip.sample_decision;
        }
    }
    int ok = tripped && c.eng.trip.cause == MD_CAUSE_BREAK_FAREND && dec > 2000 && dec < 2160;
    printf("feederd selftest: %s (cause %s, decision %.1f ms after the break)\n", ok ? "pass" : "FAIL",
           md_cause_name(c.eng.trip.cause), (double)(dec - 2000) / 4.0);
    return ok ? 0 : 1;
}

int feederd_main(int argc, char **argv)
{
    mlog_init("feederd");
    int feeder = 0;
    const char *conf = NULL, *stats = NULL;
    int print = 0;
    double duration = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--selftest"))
            return selftest();
        if (!strcmp(argv[i], "--feeder") && i + 1 < argc)
            feeder = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--conf") && i + 1 < argc)
            conf = argv[++i];
        else if (!strcmp(argv[i], "--stats") && i + 1 < argc)
            stats = argv[++i];
        else if (!strcmp(argv[i], "--print-phasors"))
            print = 1;
        else if (!strcmp(argv[i], "--duration") && i + 1 < argc)
            duration = atof(argv[++i]);
        else {
            fprintf(stderr, "usage: feederd --feeder N [--conf FILE] [--stats FILE] [--print-phasors] [--duration S] | --selftest\n");
            return 2;
        }
    }
    if (feeder < 1 || feeder > MIDAIR_MAX_FEEDERS) {
        mlog(MLOG_ERR, "--feeder 1..8 is required");
        return 2;
    }
    struct feederd_ctx *c = calloc(1, sizeof *c);
    if (!c)
        return 1;
    c->feeder = feeder;
    c->print_phasors = print;
    md_settings_default(&c->s);
    if (conf) {
        FILE *f = fopen(conf, "r");
        static MIDAIR_INSTANCE char text[65536];
        size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
        if (f)
            fclose(f);
        text[n] = '\0';
        int rc = f ? md_settings_parse(&c->s, text, feeder) : -1;
        if (rc != 0) {
            mlog(MLOG_ERR, "F%d: settings %s: %s line %d", feeder, conf, f ? "bad" : "missing", -rc);
            return 1;
        }
    }
    md_feeder_init(&c->eng, &c->s);
    c->settings_crc = settings_crc(&c->s);
    char nm[32];
    snprintf(nm, sizeof nm, "ring_F%d", feeder);
    c->ring = midair_shm_map(nm, sizeof(midair_ring), 1);
    snprintf(nm, sizeof nm, "status_F%d", feeder);
    c->st = midair_shm_map(nm, sizeof(midair_status), 1);
    c->fe_tab = midair_shm_map("farend", sizeof(midair_farend_table), 1);
    c->bk_tab = midair_shm_map("bkr", sizeof(midair_bkr_table), 1);
    if (!c->ring || !c->st || !c->fe_tab || !c->bk_tab) {
        perror("feederd: shared memory");
        return 1;
    }
    if (!midair_ring_valid(c->ring))
        midair_ring_init(c->ring, (uint32_t)feeder);
    c->st->magic = MIDAIR_TABLE_MAGIC;
    c->st->feeder = (uint32_t)feeder;
    c->ring_gen = atomic_load(&c->ring->writer_gen);
    midair_ring_reader_init(&c->rd, c->ring);
    snprintf(nm, sizeof nm, "feeder%d", feeder);
    c->srv = ipc_server_open(nm);
    if (!c->srv) {
        mlog(MLOG_ERR, "F%d: cannot open its channel", feeder);
        return 1;
    }
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    signal(SIGPIPE, SIG_IGN);
    rt_result rr = rt_setup(RT_PRIO_FEEDERD, RT_CORES_PROTECTION);
    char d[96];
    mlog(MLOG_INFO, "F%d: mode %d, %s", feeder, (int)c->s.mode, rt_describe(&rr, d, sizeof d));
    c->bkr = bkr_open(feeder, MIDAIR_ROLE_FEEDER);   /* lockoutd sees this connection; if it drops, the feeder is blind */

    uint64_t t0 = mt_now_ns(), next_pub = t0, next_print = t0 + 1000000000ull;
    while (!atomic_load(&g_stop)) {
        ipc_event ev;
        ipc_server_wait(c->srv, &ev, 2);
        drain(c);
        uint64_t now = mt_now_ns();
        resend_trip(c, now);
        if (now >= next_pub) {
            check_breaker(c);
            read_farend(c);
            publish(c);
            next_pub = now + 10000000ull;
            if (!c->bkr && now >= c->next_bkr_try_ns) {
                c->bkr = bkr_open(feeder, MIDAIR_ROLE_FEEDER);
                c->next_bkr_try_ns = now + 200000000ull;
            }
        }
        if (c->print_phasors && now >= next_print) {
            const md_feeder *f = &c->eng;
            printf("{\"event\":\"phasors\",\"feeder\":%d,\"samples\":%llu,\"I\":[%.2f,%.2f,%.2f],\"V\":[%.1f,%.1f,%.1f],"
                   "\"I1\":%.2f,\"I2\":%.2f,\"lost\":%llu,\"late\":%llu}\n", feeder, (unsigned long long)c->samples,
                   md_abs(f->ph[0]), md_abs(f->ph[1]), md_abs(f->ph[2]), md_abs(f->ph[3]), md_abs(f->ph[4]),
                   md_abs(f->ph[5]), md_abs(f->i1), md_abs(f->i2), (unsigned long long)c->lost,
                   (unsigned long long)c->deadline_miss);
            fflush(stdout);
            next_print = now + 1000000000ull;
        }
        if (duration > 0 && (double)(now - t0) / 1e9 >= duration)
            break;
    }
    if (stats) {
        FILE *f = fopen(stats, "w");
        if (f) {
            fprintf(f, "{\"feeder\":%d,\"samples\":%llu,\"lost\":%llu,\"deadline_misses\":%llu,\"max_latency_us\":%.1f,"
                       "\"blind_resets\":%llu,\"trips_sent\":%llu,\"trips_refused\":%llu,\"events\":%u}\n",
                    feeder, (unsigned long long)c->samples, (unsigned long long)c->lost,
                    (unsigned long long)c->deadline_miss, (double)c->max_lat_ns / 1000.0,
                    (unsigned long long)c->blind_resets, (unsigned long long)c->trips_sent,
                    (unsigned long long)c->trips_refused, c->eng.n_events);
            fclose(f);
        }
    }
    ipc_server_close(c->srv);
    bkr_close(c->bkr);
    return 0;
}
