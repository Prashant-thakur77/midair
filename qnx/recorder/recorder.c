/* recorder: the protection engineer's record of every event (ARCHITECTURE §1).
 *
 * Keeps the last 8 s of samples of every feeder (read from samplerd's ring,
 * never from feederd), a log of every far-end VPRES and breaker change seen,
 * and watches feederd's status block. On a trip, or on an event verdict that
 * did not trip, it waits until 3 s after the event start have arrived and
 * writes
 *     <out>/F<n>/<UTC time>_<cause>/record.cfg, record.dat   COMTRADE 1999 ASCII
 *     <out>/F<n>/<UTC time>_<cause>/event.json
 * covering 2 s before to 3 s after the event start: the 8 9-2LE channels and
 * the digital channels TRIP (feederd's decision), 52a (breaker closed, from
 * the breaker IED) and one per far-end node and phase (present in a VPRES at
 * most 20 ms old). event.json has every time stamp as smpCnt and as the
 * receive clock, the decision path and the settings hash.
 *
 * Two threads. The capture thread (priority 20, ARCHITECTURE §1) drains the ring
 * every 2 ms and, when a record's window is complete, copies it into a job
 * buffer. The writer thread (priority 19, just below) writes the files. A
 * stalled disk only delays the writing: samplerd's ring holds about 2 s, and a
 * capture loop that also did the writing would lose the trip's samples on any
 * longer stall. Service core. Buffers are allocated once at start. */
#include "recorder.h"

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "comtrade.h"
#include "fault.h"
#include "md_types.h"
#include "ring.h"
#include "mlog.h"
#include "rt.h"
#include "shm.h"
#include "tables.h"
#include "timeutil.h"

#define HIST_N 32768u                   /* samples kept per feeder: 8.2 s at 4 kHz */
#define HIST_MASK (HIST_N - 1u)
#define VLOG_N 8192u                    /* VPRES messages kept per feeder */
#define BLOG_N 256u                     /* breaker changes kept per feeder */
#define MAX_CAP 4
#define JOBS 4                          /* complete records waiting for the writer */
#define FS 4000u
#define VPRES_FRESH_NS 20000000ull

typedef struct {
    uint64_t t_ns;
    uint8_t node, present;
} vp_ev;

typedef struct {
    uint64_t t_ns;
    uint8_t closed;
} bk_ev;

typedef struct {
    bool used, is_trip;
    uint64_t trig, start, end;          /* ring indices */
    uint32_t want_pre;
    midair_status snap;
} capture;

typedef struct {
    int feeder;
    midair_ring *ring;
    midair_status *st;
    midair_ring_reader rd;
    uint64_t gen;
    midair_sample *hist;
    uint64_t head, valid_from;          /* ring index of the next sample / oldest kept since attach */
    vp_ev *vlog;
    uint64_t vlog_n;
    uint64_t vcount[MD_MAX_FAREND];
    bk_ev blog[BLOG_N];
    uint64_t blog_n;
    int last_closed;                    /* -1 never heard */
    bool primed;
    uint32_t seen_trip_seq, seen_events;
    capture cap[MAX_CAP];
    atomic_uint records, skipped;       /* skipped: no window, no free job or a failed write */
    uint64_t overrun;
    char last_dir[512];                 /* the writer's */
} rec_feeder;

/* One complete record, copied out of the history so the writer owns it. */
typedef struct {
    int state;                          /* JOB_* under rec_t.mu */
    uint64_t ticket;                    /* writing order */
    rec_feeder *F;
    bool is_trip;
    uint64_t gen, first, last, trig;    /* ring indices, last exclusive */
    uint32_t want_pre;
    midair_status snap;
    unsigned n_nodes;
    uint8_t phases[MD_MAX_FAREND];
    midair_sample *s;                   /* last - first samples, at most pre + post */
    vp_ev *v;                           /* the VPRES log, oldest first */
    uint32_t nv;
    bk_ev b[BLOG_N];
    uint32_t nb;
} job;

enum { JOB_FREE, JOB_READY, JOB_BUSY };

typedef struct {
    unsigned n;
    rec_feeder f[MIDAIR_MAX_FEEDERS];
    midair_vpres_table *vp;
    midair_bkr_table *bk;
    midair_farend_table *ft;
    const char *out;
    uint32_t pre, post;                 /* samples */
    job jobs[JOBS];
    uint64_t next_ticket;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    bool wstop;                         /* under mu: the writer exits once no job is ready */
} rec_t;

static atomic_int g_stop;

static void on_sig(int s)
{
    (void)s;
    atomic_store(&g_stop, 1);
}

static uint64_t wall_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

/* Sample receive stamp to the clock VPRES and BKR times use. */
static uint64_t rx_to_ns(uint64_t rx)
{
#if defined(__QNX__)
    return mt_cycles_to_ns(rx);
#else
    return rx;
#endif
}

static uint64_t rx_now_ns(void)
{
#if defined(__QNX__)
    return mt_cycles_to_ns(mt_cycles());
#else
    return mt_now_ns();
#endif
}

/* ---- inputs ---- */

static void poll_tables(rec_t *R, rec_feeder *F)
{
    unsigned k = (unsigned)F->feeder - 1u;
    if (R->vp && R->vp->magic == MIDAIR_TABLE_MAGIC)
        for (unsigned i = 0; i < MD_MAX_FAREND; i++) {
            const midair_vpres_slot *sl = &R->vp->slot[k][i];
            midair_vpres_slot c;
            if (!mt_seq_read(&sl->seq, &c, sl, sizeof c) || !c.valid || c.count == F->vcount[i])
                continue;
            F->vcount[i] = c.count;
            vp_ev *e = &F->vlog[F->vlog_n % VLOG_N];
            e->t_ns = c.rx_ns;
            e->node = (uint8_t)i;
            e->present = c.present;
            F->vlog_n++;
        }
    if (R->bk && R->bk->magic == MIDAIR_TABLE_MAGIC) {
        __typeof__(R->bk->b[0]) b;
        if (mt_seq_read(&R->bk->b[k].seq, &b, &R->bk->b[k], sizeof b) && b.valid && (int)b.closed != F->last_closed) {
            F->last_closed = b.closed;
            bk_ev *e = &F->blog[F->blog_n % BLOG_N];
            e->t_ns = b.rx_ns;
            e->closed = b.closed;
            F->blog_n++;
        }
    }
}

static void drain(rec_feeder *F)
{
    uint64_t gen = atomic_load_explicit(&F->ring->writer_gen, memory_order_acquire);
    if (gen != F->gen) {
        midair_ring_reader_init(&F->rd, F->ring);
        F->gen = gen;
        F->head = F->valid_from = F->rd.tail;
        for (int c = 0; c < MAX_CAP; c++)
            F->cap[c].used = false;     /* positions of the old writer mean nothing now */
    }
    midair_sample buf[512];
    for (;;) {
        uint64_t before = F->rd.overrun;
        unsigned n = midair_ring_get(&F->rd, F->ring, buf, 512);
        if (F->rd.overrun != before) {
            F->overrun += F->rd.overrun - before;
            F->valid_from = F->rd.tail - n;  /* a hole: nothing before it can go in one record */
        }
        if (!n)
            break;
        for (unsigned i = 0; i < n; i++)
            F->hist[(F->rd.tail - n + i) & HIST_MASK] = buf[i];
        F->head = F->rd.tail;
    }
}

static void add_capture(rec_t *R, rec_feeder *F, bool is_trip, uint64_t trig, const midair_status *st)
{
    capture *c = NULL;
    for (int i = 0; i < MAX_CAP && !c; i++)
        if (!F->cap[i].used)
            c = &F->cap[i];
    if (!c) {
        atomic_fetch_add(&F->skipped, 1u);
        return;
    }
    memset(c, 0, sizeof *c);
    c->used = true;
    c->is_trip = is_trip;
    c->trig = trig;
    c->start = trig > R->pre ? trig - R->pre : 0;
    c->want_pre = R->pre;
    c->end = trig + R->post;
    c->snap = *st;
}

static bool capture_pending(const rec_feeder *F)
{
    for (int i = 0; i < MAX_CAP; i++)
        if (F->cap[i].used)
            return true;
    return false;
}

static void watch_status(rec_t *R, rec_feeder *F)
{
    if (!F->st || F->st->magic != MIDAIR_TABLE_MAGIC)
        return;
    midair_status s;
    if (!mt_seq_read(&F->st->seq, &s, F->st, sizeof s))
        return;
    if (!F->primed) {
        F->seen_trip_seq = s.trip_seq;
        F->seen_events = s.n_events;
        F->primed = true;
        return;
    }
    if (s.trip_seq < F->seen_trip_seq || s.n_events < F->seen_events) {
        F->seen_trip_seq = s.trip_seq;      /* feederd restarted */
        F->seen_events = s.n_events;
        return;
    }
    if (s.ring_gen != F->gen)
        return;                             /* feederd's positions are from another ring writer */
    if (s.trip_seq != F->seen_trip_seq) {
        F->seen_trip_seq = s.trip_seq;
        uint64_t back = s.trip.sample_decision - s.trip.sample_event;
        uint64_t trig = s.trip_ring_pos > back ? s.trip_ring_pos - back : 0;
        add_capture(R, F, true, trig, &s);
    }
    if (s.n_events != F->seen_events) {
        F->seen_events = s.n_events;
        /* an event that tripped is in the trip record; one record per quiet event at a time */
        if (!s.last_event.trip && !capture_pending(F)) {
            uint64_t back = s.last_event.sample_decision - s.last_event.sample_event;
            uint64_t trig = s.event_ring_pos > back ? s.event_ring_pos - back : 0;
            add_capture(R, F, false, trig, &s);
        }
    }
}

/* ---- output ---- */

typedef struct {
    const job *J;
    unsigned n_nodes;
    uint8_t phases[MD_MAX_FAREND];
    bool trip_known;
    uint64_t trip_pos;
    /* merge cursors over the logs (samples are visited in order) */
    uint32_t vi, bi;
    uint64_t v_last_t[MD_MAX_FAREND];
    uint8_t v_last[MD_MAX_FAREND];
    int b_last;
} dig_ctx;

static void dig_reset(dig_ctx *d)
{
    d->vi = d->bi = 0;
    memset(d->v_last_t, 0, sizeof d->v_last_t);
    memset(d->v_last, 0, sizeof d->v_last);
    d->b_last = 0;
}

static void get_sample(void *ctx, uint32_t i, int32_t v[8], uint16_t *dig)
{
    dig_ctx *d = ctx;
    const job *J = d->J;
    if (i == 0)
        dig_reset(d);
    uint64_t pos = J->first + i;
    const midair_sample *s = &J->s[i];
    memcpy(v, s->v, sizeof s->v);
    uint64_t t = rx_to_ns(s->rx_cycles);
    while (d->vi < J->nv && J->v[d->vi].t_ns <= t) {
        const vp_ev *e = &J->v[d->vi];
        if (e->node < MD_MAX_FAREND) {
            d->v_last_t[e->node] = e->t_ns;
            d->v_last[e->node] = e->present;
        }
        d->vi++;
    }
    while (d->bi < J->nb && J->b[d->bi].t_ns <= t)
        d->b_last = J->b[d->bi++].closed;
    uint16_t bits = 0;
    if (d->trip_known && pos >= d->trip_pos)
        bits |= 1u;
    if (d->b_last)
        bits |= 2u;
    unsigned ch = 2;
    for (unsigned n = 0; n < d->n_nodes; n++) {
        bool fresh = d->v_last_t[n] && t - d->v_last_t[n] <= VPRES_FRESH_NS;
        for (unsigned p = 0; p < 3; p++)
            if (d->phases[n] & (1u << p)) {
                if (fresh && (d->v_last[n] & (1u << p)) && ch < CT_MAX_DIG)
                    bits |= (uint16_t)(1u << ch);
                ch++;
            }
    }
    *dig = bits;
}

static int mkdirs(const char *path)
{
    char tmp[512];
    snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; p++)
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST)
                return -1;
            *p = '/';
        }
    return mkdir(tmp, 0755) != 0 && errno != EEXIST ? -1 : 0;
}

static void put_path(FILE *f, uint32_t path)
{
    fputc('[', f);
    int first = 1;
    for (unsigned b = 0; b < MD_PATH_BITS; b++)
        if (path & (1u << b)) {
            fprintf(f, "%s\"%s\"", first ? "" : ",", md_path_name(b));
            first = 0;
        }
    fputc(']', f);
}

static void put_decision(FILE *f, const char *key, const md_decision *d)
{
    fprintf(f, "\"%s\":{\"trip\":%s,\"cause\":\"%s\",\"phases\":%u,\"sample_event\":%llu,\"sample_decision\":%llu,"
               "\"margin\":%.4f,\"path\":",
            key, d->trip ? "true" : "false", md_cause_name(d->cause), d->phases,
            (unsigned long long)d->sample_event, (unsigned long long)d->sample_decision, (double)d->margin);
    put_path(f, d->path);
    fputc('}', f);
}

/* Copy a complete capture out of the history into a free job (capture thread). */
static void make_job(rec_t *R, rec_feeder *F, const capture *c)
{
    uint64_t oldest = F->head > HIST_N - 1024u ? F->head - (HIST_N - 1024u) : 0;
    if (oldest < F->valid_from)
        oldest = F->valid_from;
    uint64_t first = c->start < oldest ? oldest : c->start;
    uint64_t last = c->end < F->head ? c->end : F->head;   /* exclusive */
    if (last <= first || c->trig < first || c->trig >= last || last - first > R->pre + R->post) {
        atomic_fetch_add(&F->skipped, 1u);
        return;
    }
    pthread_mutex_lock(&R->mu);
    job *J = NULL;
    for (int i = 0; i < JOBS && !J; i++)
        if (R->jobs[i].state == JOB_FREE)
            J = &R->jobs[i];
    if (J)
        J->state = JOB_BUSY;            /* being filled */
    pthread_mutex_unlock(&R->mu);
    if (!J) {
        atomic_fetch_add(&F->skipped, 1u);
        mlog(MLOG_ERR, "F%d: %u records already waiting for the disk; this one is dropped", F->feeder, JOBS);
        return;
    }
    J->F = F;
    J->is_trip = c->is_trip;
    J->gen = F->gen;
    J->first = first;
    J->last = last;
    J->trig = c->trig;
    J->want_pre = c->want_pre;
    J->snap = c->snap;
    for (uint64_t p = first; p < last; p++)
        J->s[p - first] = F->hist[p & HIST_MASK];
    J->nv = 0;
    for (uint64_t i = F->vlog_n > VLOG_N ? F->vlog_n - VLOG_N : 0; i < F->vlog_n; i++)
        J->v[J->nv++] = F->vlog[i % VLOG_N];
    J->nb = 0;
    for (uint64_t i = F->blog_n > BLOG_N ? F->blog_n - BLOG_N : 0; i < F->blog_n; i++)
        J->b[J->nb++] = F->blog[i % BLOG_N];
    J->n_nodes = 0;
    unsigned k = (unsigned)F->feeder - 1u;
    if (R->ft && R->ft->magic == MIDAIR_TABLE_MAGIC) {
        __typeof__(R->ft->f[0]) fe;
        if (mt_seq_read(&R->ft->f[k].seq, &fe, &R->ft->f[k], sizeof fe)) {
            J->n_nodes = fe.fe.n_nodes <= MD_MAX_FAREND ? fe.fe.n_nodes : MD_MAX_FAREND;
            for (unsigned i = 0; i < J->n_nodes; i++)
                J->phases[i] = fe.fe.node[i].phases;
        }
    }
    pthread_mutex_lock(&R->mu);
    J->ticket = R->next_ticket++;
    J->state = JOB_READY;
    pthread_cond_signal(&R->cv);
    pthread_mutex_unlock(&R->mu);
}

/* Write one job's files (writer thread). */
static void write_job(rec_t *R, job *J)
{
    rec_feeder *F = J->F;
    const capture cc = { .used = true, .is_trip = J->is_trip, .trig = J->trig, .want_pre = J->want_pre, .snap = J->snap };
    const capture *c = &cc;
    uint64_t first = J->first, last = J->last;
    uint32_t n = (uint32_t)(last - first);
    const md_decision *dec = c->is_trip ? &c->snap.trip : &c->snap.last_event;
    const midair_sample *s0 = &J->s[0];
    const midair_sample *sT = &J->s[c->trig - first];
    const midair_sample *sN = &J->s[last - 1 - first];
    uint64_t now_rx = rx_now_ns(), now_wall = wall_ns();
    uint64_t t0 = rx_to_ns(s0->rx_cycles);
    uint64_t start_wall = now_wall - (now_rx > t0 ? now_rx - t0 : 0);
    uint64_t trig_wall = start_wall + (rx_to_ns(sT->rx_cycles) - t0);

    char dir[512], base[600];
    time_t sec = (time_t)(trig_wall / 1000000000ull);
    struct tm tm;
    gmtime_r(&sec, &tm);
    snprintf(dir, sizeof dir, "%s/F%d/%04d%02d%02dT%02d%02d%02d.%03u_%s", R->out, F->feeder, tm.tm_year + 1900,
             tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec,
             (unsigned)((trig_wall % 1000000000ull) / 1000000ull), c->is_trip ? md_cause_name(dec->cause) : "event");
    if (mkdirs(dir) != 0) {
        mlog(MLOG_ERR, "%s: %s", dir, strerror(errno));
        atomic_fetch_add(&F->skipped, 1u);
        return;
    }

    dig_ctx d;
    memset(&d, 0, sizeof d);
    d.J = J;
    d.n_nodes = J->n_nodes;
    memcpy(d.phases, J->phases, sizeof d.phases);
    if (c->snap.trip_seq > 0) {
        d.trip_known = true;
        d.trip_pos = c->snap.trip_ring_pos;
    }
    static char names[CT_MAX_DIG][16];
    ct_meta m;
    memset(&m, 0, sizeof m);
    m.station = "MIDAIR";
    char dev[16];
    snprintf(dev, sizeof dev, "F%d", F->feeder);
    m.device = dev;
    m.line_hz = 60.0;
    m.fs = FS;
    m.start_wall_ns = start_wall;
    m.trigger_index = (uint32_t)(c->trig - first);
    m.dig_name[m.n_dig++] = "TRIP";
    m.dig_name[m.n_dig++] = "52a";
    for (unsigned i = 0; i < d.n_nodes; i++)
        for (unsigned p = 0; p < 3; p++)
            if ((d.phases[i] & (1u << p)) && m.n_dig < CT_MAX_DIG) {
                snprintf(names[m.n_dig], sizeof names[0], "VPRES_N%u%c", i & 0xffu, "ABC"[p]); /* node index < 256 */
                m.dig_name[m.n_dig] = names[m.n_dig];
                m.n_dig++;
            }
    snprintf(base, sizeof base, "%s/record", dir);
    if (ct_write(base, &m, n, get_sample, &d) != 0) {
        mlog(MLOG_ERR, "%s: write failed", base);
        atomic_fetch_add(&F->skipped, 1u);
        return;
    }
    uint64_t lost = 0;
    for (uint64_t p = first; p < last; p++)
        lost += J->s[p - first].gap;

    char path[700];
    snprintf(path, sizeof path, "%s/event.json", dir);
    FILE *f = fopen(path, "w");
    if (!f) {
        atomic_fetch_add(&F->skipped, 1u);
        return;
    }
    uint64_t dpos = c->is_trip ? c->snap.trip_ring_pos : c->snap.event_ring_pos;
    bool dpos_in = dpos >= first && dpos < last;
    const midair_sample *sD = dpos_in ? &J->s[dpos - first] : NULL;
    fprintf(f, "{\"feeder\":%d,\"kind\":\"%s\",\"platform\":\"%s\",\"record\":\"record.cfg\",\"fs\":%u,", F->feeder,
            c->is_trip ? "trip" : "event",
#if defined(__QNX__)
            "qnx",
#else
            "host",
#endif
            FS);
    put_decision(f, "decision", dec);
    /* the relay's own measurements at the verdict (features), for the decision in words */
    const float *ft = c->snap.features;
    fprintf(f, ",\"measures\":{\"i_change\":[%.4f,%.4f,%.4f],\"v_pu\":[%.4f,%.4f,%.4f],\"farend_lost_frac\":%.3f,"
               "\"farend_data\":%s}",
            (double)ft[6], (double)ft[7], (double)ft[8], (double)ft[9], (double)ft[10], (double)ft[11], (double)ft[25],
            ft[26] > 0.5f ? "true" : "false");
    fprintf(f, ",\"settings_crc\":\"0x%08x\",\"samples\":%u,\"pre_samples\":%llu,\"post_samples\":%llu,"
               "\"pre_truncated\":%llu,\"lost_in_record\":%llu,",
            c->snap.settings_crc, n, (unsigned long long)(c->trig - first), (unsigned long long)(last - c->trig),
            (unsigned long long)(c->trig - first < c->want_pre ? c->want_pre - (c->trig - first) : 0),
            (unsigned long long)lost);
    fprintf(f, "\"ring\":{\"gen\":%llu,\"first\":%llu,\"trigger\":%llu,\"decision\":%llu,\"last\":%llu},",
            (unsigned long long)J->gen, (unsigned long long)first, (unsigned long long)c->trig,
            (unsigned long long)dpos, (unsigned long long)(last - 1));
    fprintf(f, "\"smpcnt\":{\"first\":%u,\"trigger\":%u,\"decision\":%d,\"last\":%u},", s0->smpcnt, sT->smpcnt,
            sD ? (int)sD->smpcnt : -1, sN->smpcnt);
    fprintf(f, "\"rx_clock\":{\"unit\":\"%s\",\"per_sec\":%llu,\"first\":%llu,\"trigger\":%llu,\"decision\":%llu,"
               "\"last\":%llu,\"trip_decision\":%llu},",
#if defined(__QNX__)
            "ClockCycles", (unsigned long long)mt_cycles_per_sec(),
#else
            "monotonic_ns", 1000000000ull,
#endif
            (unsigned long long)s0->rx_cycles, (unsigned long long)sT->rx_cycles,
            (unsigned long long)(sD ? sD->rx_cycles : 0), (unsigned long long)sN->rx_cycles,
            (unsigned long long)(c->snap.trip_seq ? c->snap.trip_cycles : 0));
    fprintf(f, "\"digital\":[");
    for (unsigned i = 0; i < m.n_dig; i++)
        fprintf(f, "%s\"%s\"", i ? "," : "", m.dig_name[i]);
    fprintf(f, "],\"start_utc_ns\":%llu,\"trigger_utc_ns\":%llu}\n", (unsigned long long)start_wall,
            (unsigned long long)trig_wall);
    int bad = ferror(f);
    if (fclose(f) != 0 || bad) {
        atomic_fetch_add(&F->skipped, 1u);
        return;
    }
    atomic_fetch_add(&F->records, 1u);
    snprintf(F->last_dir, sizeof F->last_dir, "%s", dir);
    printf("{\"ev\":\"record\",\"feeder\":%d,\"kind\":\"%s\",\"cause\":\"%s\",\"dir\":\"%s\",\"samples\":%u}\n",
           F->feeder, c->is_trip ? "trip" : "event", md_cause_name(dec->cause), dir, n);
    fflush(stdout);
}

static void finish_captures(rec_t *R, rec_feeder *F, bool force)
{
    for (int i = 0; i < MAX_CAP; i++) {
        capture *c = &F->cap[i];
        if (c->used && (F->head >= c->end || force)) {
            make_job(R, F, c);
            c->used = false;
        }
    }
}

/* Write the oldest ready job; false when none is ready. */
static bool write_one(rec_t *R)
{
    pthread_mutex_lock(&R->mu);
    job *J = NULL;
    for (int i = 0; i < JOBS; i++)
        if (R->jobs[i].state == JOB_READY && (!J || R->jobs[i].ticket < J->ticket))
            J = &R->jobs[i];
    if (J)
        J->state = JOB_BUSY;
    pthread_mutex_unlock(&R->mu);
    if (!J)
        return false;
    write_job(R, J);
    pthread_mutex_lock(&R->mu);
    J->state = JOB_FREE;
    pthread_mutex_unlock(&R->mu);
    return true;
}

static void storage_fault(void)
{
    if (fault_armed("recorder_stall")) {
        /* fault campaign only: the disk stops answering for 5 s, as a blocked write or fsync would */
        mlog(MLOG_ERR, "fault hook: storage stalled for 5 s");
        struct timespec st = { 5, 0 };
        while (nanosleep(&st, &st) == -1 && errno == EINTR) {
        }
    }
}

static void *writer(void *arg)
{
    rec_t *R = arg;
    rt_setup(RT_PRIO_RECORDER - 1, RT_CORES_SERVICE);
    for (;;) {
        storage_fault();
        while (write_one(R))
            storage_fault();
        pthread_mutex_lock(&R->mu);
        bool ready = false;
        for (int i = 0; i < JOBS; i++)
            ready |= R->jobs[i].state == JOB_READY;
        if (!ready && R->wstop) {
            pthread_mutex_unlock(&R->mu);
            break;
        }
        if (!ready) {
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME, &ts);
            mt_ts_add_ns(&ts, 100000000);
            pthread_cond_timedwait(&R->cv, &R->mu, &ts);
        }
        pthread_mutex_unlock(&R->mu);
    }
    return NULL;
}

static int jobs_init(rec_t *R)
{
    pthread_mutex_init(&R->mu, NULL);
    pthread_cond_init(&R->cv, NULL);
    for (int i = 0; i < JOBS; i++) {
        job *J = &R->jobs[i];
        J->state = JOB_FREE;
        J->s = calloc(R->pre + R->post, sizeof *J->s);
        J->v = calloc(VLOG_N, sizeof *J->v);
        if (!J->s || !J->v)
            return -1;
    }
    return 0;
}

/* ---- selftest: a synthetic feeder through the whole path, no shared memory ---- */

static int selftest(void)
{
    static rec_t R;
    static midair_sample hist[HIST_N];
    static vp_ev vlog[VLOG_N];
    memset(&R, 0, sizeof R);
    R.pre = 8;
    R.post = 12;
    char tmpl[] = "/tmp/midair-rec-XXXXXX";
    if (!mkdtemp(tmpl))
        return 1;
    R.out = tmpl;
    rec_feeder *F = &R.f[0];
    F->feeder = 1;
    F->hist = hist;
    F->vlog = vlog;
    F->last_closed = -1;
    for (uint64_t p = 0; p < 100; p++) {
        midair_sample *s = &hist[p];
        memset(s, 0, sizeof *s);
        s->smpcnt = (uint16_t)(p % 4000u);
        s->rx_cycles = 1000000000ull + p * 250000ull;
        for (int c = 0; c < 8; c++)
            s->v[c] = (int32_t)(c * 1000 + (int)p) * (c == 0 ? 3000 : 1);   /* Ia large: needs a divisor */
    }
    F->head = 100;
    F->vlog[0] = (vp_ev){ 1000000000ull, 0, 7 };
    F->vlog_n = 1;
    F->blog[0] = (bk_ev){ 1000000000ull, 1 };
    F->blog_n = 1;
    midair_status st;
    memset(&st, 0, sizeof st);
    st.trip_seq = 1;
    st.trip_ring_pos = 52;
    st.trip.trip = true;
    st.trip.cause = MD_CAUSE_BREAK_FAREND;
    st.trip.sample_event = 1000;
    st.trip.sample_decision = 1002;
    st.trip.path = MD_PATH_FAREND_LOST;
    static midair_farend_table ft;
    memset(&ft, 0, sizeof ft);
    ft.magic = MIDAIR_TABLE_MAGIC;
    ft.f[0].fe.n_nodes = 1;
    ft.f[0].fe.node[0].phases = 7;
    R.ft = &ft;
    int fails = jobs_init(&R) != 0;
    add_capture(&R, F, true, 50, &st);
    finish_captures(&R, F, false);
    /* the record is copied out when its window is complete: what the ring
     * writes over afterwards (during a stalled write) does not change it */
    for (uint64_t p = 0; p < 100; p++)
        memset(&hist[p], 0x55, sizeof hist[p]);
    fails += !write_one(&R) || write_one(&R);
    fails += atomic_load(&F->records) != 1;
    fails += ct_divisor(99999) != 1 || ct_divisor(100000) != 2 || ct_divisor(199998) != 2 || ct_divisor(199999) != 3;
    char line[256] = "", p[700];
    snprintf(p, sizeof p, "%s/record.cfg", F->last_dir);
    FILE *f = fopen(p, "r");
    for (int i = 0; f && i < 2 && fgets(line, sizeof line, f); i++) {
    }
    if (f)
        fclose(f);
    fails += strncmp(line, "13,8A,5D", 8) != 0;     /* 8 analog + TRIP, 52a, three VPRES phases */
    snprintf(p, sizeof p, "%s/record.dat", F->last_dir);
    f = fopen(p, "r");
    long a2 = 0;
    fails += !f || !fgets(line, sizeof line, f) || sscanf(line, "%*[^,],%*[^,],%*[^,],%ld", &a2) != 1;
    fails += a2 != 1042;                            /* Ib of sample 42, the first in the record */
    if (f)
        fclose(f);
    /* every job taken: the next complete record is dropped and counted, nothing blocks */
    for (int i = 0; i < JOBS; i++)
        R.jobs[i].state = JOB_READY;
    add_capture(&R, F, true, 50, &st);
    unsigned sk = atomic_load(&F->skipped);
    finish_captures(&R, F, false);
    fails += atomic_load(&F->skipped) != sk + 1;
    for (int i = 0; i < JOBS; i++)
        R.jobs[i].state = JOB_FREE;
    static const char *const files[] = { "record.cfg", "record.dat", "event.json" };
    for (int i = 0; i < 3; i++) {
        snprintf(p, sizeof p, "%s/%s", F->last_dir, files[i]);
        fails += remove(p) != 0;
    }
    rmdir(F->last_dir);
    snprintf(p, sizeof p, "%s/F1", tmpl);
    rmdir(p);
    rmdir(tmpl);
    printf("recorder selftest: %s\n", fails ? "FAIL" : "pass");
    return fails ? 1 : 0;
}

int recorder_main(int argc, char **argv)
{
    mlog_init("recorder");
    static rec_t R;
    memset(&R, 0, sizeof R);
    R.out = "evidence/events";
    R.pre = 2 * FS;
    R.post = 3 * FS;
    double duration = 0;
    unsigned feeders = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--selftest"))
            return selftest();
        if (!strcmp(argv[i], "--feeders") && i + 1 < argc)
            feeders = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--out") && i + 1 < argc)
            R.out = argv[++i];
        else if (!strcmp(argv[i], "--pre-ms") && i + 1 < argc)
            R.pre = (uint32_t)(atof(argv[++i]) * FS / 1000.0);
        else if (!strcmp(argv[i], "--post-ms") && i + 1 < argc)
            R.post = (uint32_t)(atof(argv[++i]) * FS / 1000.0);
        else if (!strcmp(argv[i], "--duration") && i + 1 < argc)
            duration = atof(argv[++i]);
        else {
            fprintf(stderr, "usage: recorder --feeders N [--out DIR] [--pre-ms 2000] [--post-ms 3000] [--duration S]"
                            " | --selftest\n");
            return 2;
        }
    }
    if (feeders < 1 || feeders > MIDAIR_MAX_FEEDERS || R.pre + R.post + 2048u > HIST_N - 1024u) {
        mlog(MLOG_ERR, "--feeders 1..%d required; pre + post at most %u ms", MIDAIR_MAX_FEEDERS,
                (HIST_N - 3072u) * 1000u / FS);
        return 2;
    }
    R.n = feeders;
    R.vp = midair_shm_map("vpres", sizeof(midair_vpres_table), 1);
    R.bk = midair_shm_map("bkr", sizeof(midair_bkr_table), 1);
    R.ft = midair_shm_map("farend", sizeof(midair_farend_table), 1);
    for (unsigned k = 0; k < R.n; k++) {
        rec_feeder *F = &R.f[k];
        F->feeder = (int)k + 1;
        F->last_closed = -1;
        char nm[32];
        snprintf(nm, sizeof nm, "ring_F%u", k + 1);
        F->ring = midair_shm_map(nm, sizeof(midair_ring), 1);
        snprintf(nm, sizeof nm, "status_F%u", k + 1);
        F->st = midair_shm_map(nm, sizeof(midair_status), 1);
        F->hist = calloc(HIST_N, sizeof *F->hist);
        F->vlog = calloc(VLOG_N, sizeof *F->vlog);
        if (!F->ring || !F->st || !F->hist || !F->vlog) {
            mlog(MLOG_ERR, "F%u: %s", k + 1, strerror(errno));
            return 1;
        }
        F->gen = atomic_load(&F->ring->writer_gen);
        midair_ring_reader_init(&F->rd, F->ring);
        F->head = F->valid_from = F->rd.tail;
    }
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    if (jobs_init(&R) != 0) {
        mlog(MLOG_ERR, "job buffers: %s", strerror(errno));
        return 1;
    }
    rt_result rr = rt_setup(RT_PRIO_RECORDER, RT_CORES_SERVICE);
    char d[96];
    mlog(MLOG_INFO, "%u feeders -> %s, %s", R.n, R.out, rt_describe(&rr, d, sizeof d));
    pthread_t wt;
    if (pthread_create(&wt, NULL, writer, &R) != 0) {
        mlog(MLOG_ERR, "writer thread: %s", strerror(errno));
        return 1;
    }
    struct timespec next;
    clock_gettime(CLOCK_MONOTONIC, &next);
    uint64_t t0 = mt_now_ns();
    while (!atomic_load(&g_stop)) {
        for (unsigned k = 0; k < R.n; k++) {
            rec_feeder *F = &R.f[k];
            poll_tables(&R, F);
            drain(F);
            watch_status(&R, F);
            finish_captures(&R, F, false);
        }
        if (duration > 0 && (double)(mt_now_ns() - t0) / 1e9 >= duration)
            break;
        mt_ts_add_ns(&next, 2000000);
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL) == EINTR && !atomic_load(&g_stop)) {
        }
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        if (mt_ts_diff_ns(&ts, &next) > 10000000)
            next = ts;      /* fell far behind: do not try to catch up */
    }
    for (unsigned k = 0; k < R.n; k++) {
        drain(&R.f[k]);
        finish_captures(&R, &R.f[k], true);     /* stopping: write what we have */
    }
    pthread_mutex_lock(&R.mu);
    R.wstop = true;
    pthread_cond_signal(&R.cv);
    pthread_mutex_unlock(&R.mu);
    pthread_join(wt, NULL);
    for (unsigned k = 0; k < R.n; k++)
        mlog(MLOG_INFO, "F%u %u records, %u skipped, %llu samples overrun", k + 1, atomic_load(&R.f[k].records),
                atomic_load(&R.f[k].skipped), (unsigned long long)R.f[k].overrun);
    return 0;
}
