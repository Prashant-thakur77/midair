#include "crewd.h"

#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "bkr.h"
#include "cw_proto.h"
#include "fault.h"
#include "farend.h"
#include "feeder.h"
#include "ipc.h"
#include "mlog.h"
#include "ring.h"
#include "rt.h"
#include "shm.h"
#include "timeutil.h"

#define MAX_CLIENTS 16
#define IN_CAP 8192
#define OUT_CAP (256 * 1024)
#define STATE_CAP (128 * 1024)
#define WAVE_CAP (48 * 1024)
#define LABELS_CAP (64 * 1024)
#define EVENTS_CAP (48 * 1024)
#define MAX_EVENTS 200
#define TICK_NS 100000000ull
#define WAVE_SAMPLES 800u       /* 200 ms at 4 kHz */
#define WAVE_DECIM 4u           /* sent at 1 kHz */
#define CLOSE_RATE_N 4          /* close requests per client per 10 s */
#define PIN_FAIL_N 5            /* wrong PINs in 60 s before crewd stops forwarding for 60 s */

typedef enum { CL_FREE = 0, CL_HTTP, CL_WS } cl_kind;

typedef struct {
    int fd;
    cl_kind kind;
    uint8_t in[IN_CAP];
    size_t in_n;
    uint8_t out[OUT_CAP];
    size_t out_head, out_n;
    int file_fd;
    uint64_t file_left;
    bool close_after;
    int watch;                  /* feeder whose waveforms this screen wants (0 none) */
    uint64_t close_t[CLOSE_RATE_N];
    uint32_t dropped_run;       /* frames dropped in a row because the screen does not read */
    uint32_t events_sent;       /* events list version this screen has */
    uint64_t t_open;
} client;

typedef struct {
    unsigned n;
    const char *www, *events, *evidence, *labels_path, *site;
    int port;
    int lfd;
    const midair_status *st[MIDAIR_MAX_FEEDERS];
    const midair_ring *ring[MIDAIR_MAX_FEEDERS];
    const midair_farend_table *ft;
    const midair_bkr_table *bk;
    bkr_conn *bc[MIDAIR_MAX_FEEDERS];
    uint64_t bc_retry_ns;
    midair_bkr_status lock[MIDAIR_MAX_FEEDERS];
    bool lock_ok[MIDAIR_MAX_FEEDERS];
    bool lock_warned[MIDAIR_MAX_FEEDERS];
    uint8_t brk_closed[MIDAIR_MAX_FEEDERS];
    bool brk_seen[MIDAIR_MAX_FEEDERS];
    uint64_t opened_ns[MIDAIR_MAX_FEEDERS], trip_ns[MIDAIR_MAX_FEEDERS];
    uint32_t trip_seq[MIDAIR_MAX_FEEDERS];
    /* the last trip, kept here: feederd clears its own when the feeder is re-armed */
    md_decision last_trip[MIDAIR_MAX_FEEDERS];
    uint64_t last_trip_wall_ms[MIDAIR_MAX_FEEDERS];
    char labels_json[LABELS_CAP];
    size_t labels_n;
    time_t labels_mtime;
    off_t labels_size;
    char events_json[EVENTS_CAP];
    size_t events_n;
    uint32_t events_version;
    uint64_t events_hash;
    uint64_t pin_fail[PIN_FAIL_N];
    uint64_t pin_block_until;
    uint64_t seq;
    client cl[MAX_CLIENTS];
} crewd_t;

static atomic_int g_stop;

static void on_sig(int s)
{
    (void)s;
    atomic_store(&g_stop, 1);
}

/* ---------------- JSON building ---------------- */

typedef struct {
    char *b;
    size_t cap, n;
    bool bad;
} jbuf;

static void jp(jbuf *j, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void jp(jbuf *j, const char *fmt, ...)
{
    if (j->bad)
        return;
    va_list ap;
    va_start(ap, fmt);
    int w = vsnprintf(j->b + j->n, j->cap - j->n, fmt, ap);
    va_end(ap);
    if (w < 0 || (size_t)w >= j->cap - j->n)
        j->bad = true;
    else
        j->n += (size_t)w;
}

static void j_floats(jbuf *j, const float *v, unsigned n, const char *fmt)
{
    jp(j, "[");
    for (unsigned i = 0; i < n; i++) {
        jp(j, i ? "," : "");
        jp(j, fmt, (double)v[i]);
    }
    jp(j, "]");
}

static const char *state_name(uint32_t s)
{
    static const char *N[] = { "warmup", "normal", "event", "holdoff", "tripped", "open" };
    return s < sizeof N / sizeof N[0] ? N[s] : "unknown";
}

static const char *lock_name(unsigned s)
{
    static const char *N[] = { "closed", "tripped", "locked", "close_pending_test" };
    return s < sizeof N / sizeof N[0] ? N[s] : "unknown";
}

static void j_decision(jbuf *j, const md_decision *d)
{
    jp(j, "{\"trip\":%s,\"cause\":\"%s\",\"phases\":%u,\"sample_event\":%llu,\"sample_decision\":%llu,"
          "\"decision_ms\":%.2f,\"margin\":%.4f,\"path\":[",
       d->trip ? "true" : "false", md_cause_name(d->cause), d->phases, (unsigned long long)d->sample_event,
       (unsigned long long)d->sample_decision,
       d->sample_decision >= d->sample_event ? (double)(d->sample_decision - d->sample_event) / 4.0 : 0.0,
       (double)d->margin);
    bool first = true;
    for (unsigned b = 0; b < MD_PATH_BITS; b++)
        if ((d->path >> b) & 1u) {
            const char *nm = md_path_name(b);
            jp(j, "%s\"%s\"", first ? "" : ",", nm ? nm : "?");
            first = false;
        }
    jp(j, "]}");
}

int cw_state_feeder_json(char *buf, size_t cap, int feeder, const midair_status *c, uint64_t now_ns)
{
    jbuf j = { buf, cap, 0, false };
    if (!c || c->magic != MIDAIR_TABLE_MAGIC) {
        jp(&j, "null");
        return j.bad ? -1 : (int)j.n;
    }
    double age = now_ns > c->heartbeat_ns ? (double)(now_ns - c->heartbeat_ns) / 1e6 : 0.0;
    jp(&j, "{\"feeder\":%d,\"alive\":%s,\"age_ms\":%.1f,\"state\":\"%s\",\"mode\":%u,\"i_rms\":", feeder,
       age < 500.0 ? "true" : "false", age, state_name(c->state), c->mode);
    j_floats(&j, c->i_rms, 3, "%.2f");
    jp(&j, ",\"v_rms\":");
    j_floats(&j, c->v_rms, 3, "%.1f");
    jp(&j, ",\"i_ang\":");
    j_floats(&j, c->i_ang, 3, "%.1f");
    jp(&j, ",\"v_ang\":");
    j_floats(&j, c->v_ang, 3, "%.1f");
    float seq[3] = { c->i0, c->i1, c->i2 };
    jp(&j, ",\"i012\":");
    j_floats(&j, seq, 3, "%.2f");
    jp(&j, ",\"samples\":%llu,\"lost_samples\":%llu,\"deadline_misses\":%llu,\"max_latency_us\":%.1f,"
           "\"farend_nodes\":%u,\"n_events\":%u,\"trip_seq\":%u,\"evidence_id\":%u,\"settings_crc\":\"%08x\","
           "\"last_event\":",
       (unsigned long long)c->samples, (unsigned long long)c->lost_samples, (unsigned long long)c->deadline_misses,
       (double)c->max_latency_ns / 1e3, c->farend_nodes, c->n_events, c->trip_seq, c->evidence_id,
       (unsigned)c->settings_crc);
    j_decision(&j, &c->last_event);
    jp(&j, ",\"trip\":");
    j_decision(&j, &c->trip);
    /* the numbers behind the decision, for the sentence on the events screen */
    const float *f = c->features;
    jp(&j, ",\"measures\":{\"i_change\":");
    j_floats(&j, f + 6, 3, "%.4f");
    jp(&j, ",\"v_pu\":");
    j_floats(&j, f + 9, 3, "%.4f");
    jp(&j, ",\"farend_lost_frac\":%.3f,\"ms_since_event\":%.1f}}", (double)f[25], (double)f[27] * 100.0);
    return j.bad ? -1 : (int)j.n;
}

/* ---------------- clients ---------------- */

static void cl_reset(client *c)
{
    if (c->fd >= 0)
        close(c->fd);
    if (c->file_fd >= 0)
        close(c->file_fd);
    c->fd = -1;
    c->file_fd = -1;
    c->kind = CL_FREE;
    c->in_n = c->out_head = c->out_n = 0;
    c->file_left = 0;
    c->close_after = false;
    c->watch = 0;
    c->dropped_run = 0;
    c->events_sent = 0;
    c->t_open = 0;
    memset(c->close_t, 0, sizeof c->close_t);
}

static size_t cl_space(const client *c)
{
    return OUT_CAP - c->out_n;
}

static bool cl_put(client *c, const void *p, size_t n)
{
    if (n > cl_space(c))
        return false;
    if (c->out_head + c->out_n + n > OUT_CAP) {
        memmove(c->out, c->out + c->out_head, c->out_n);
        c->out_head = 0;
    }
    memcpy(c->out + c->out_head + c->out_n, p, n);
    c->out_n += n;
    return true;
}

static bool ws_send(client *c, int opcode, const void *p, size_t n)
{
    uint8_t h[10];
    size_t hl = cw_ws_header(h, opcode, n);
    if (hl + n > cl_space(c)) {
        c->dropped_run++;
        return false;
    }
    c->dropped_run = 0;
    cl_put(c, h, hl);
    cl_put(c, p, n);
    return true;
}

static void http_reply(client *c, int code, const char *reason, const char *type, const char *body)
{
    char h[512];
    size_t bl = body ? strlen(body) : 0;
    int n = snprintf(h, sizeof h,
                     "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\n"
                     "X-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n",
                     code, reason, type, bl);
    cl_put(c, h, (size_t)n);
    if (bl)
        cl_put(c, body, bl);
    c->close_after = true;
}

static void http_error(client *c, int code, const char *reason)
{
    char body[96];
    snprintf(body, sizeof body, "%d %s\n", code, reason);
    http_reply(c, code, reason, "text/plain; charset=utf-8", body);
}

/* Serve a file under root; returns false if it does not exist as a regular file. */
static bool serve_file(client *c, const char *root, const char *rel, bool head, bool attach)
{
    char path[512];
    if ((size_t)snprintf(path, sizeof path, "%s%s", root, rel) >= sizeof path)
        return false;
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return false;
    struct stat sb;
    if (fstat(fd, &sb) != 0 || !S_ISREG(sb.st_mode)) {
        close(fd);
        return false;
    }
    const char *base = strrchr(rel, '/');
    char h[1024];
    int n = snprintf(h, sizeof h,
                     "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %lld\r\nCache-Control: no-cache\r\n"
                     "X-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\n"
                     "Content-Security-Policy: default-src 'self'; connect-src 'self' ws: wss:; img-src 'self' data:; "
                     "style-src 'self' 'unsafe-inline'\r\n%s%s%s"
                     "Connection: close\r\n\r\n",
                     cw_mime(rel), (long long)sb.st_size, attach ? "Content-Disposition: attachment; filename=\"" : "",
                     attach ? (base ? base + 1 : rel) : "", attach ? "\"\r\n" : "");
    cl_put(c, h, (size_t)n);
    if (head || sb.st_size == 0)
        close(fd);
    else {
        c->file_fd = fd;
        c->file_left = (uint64_t)sb.st_size;
    }
    c->close_after = true;
    return true;
}

/* ---------------- the state message ---------------- */

static void refresh_lock(crewd_t *D, uint64_t now)
{
    for (unsigned k = 0; k < D->n; k++) {
        if (!D->bc[k]) {
            if (now < D->bc_retry_ns)
                continue;
            errno = 0;
            D->bc[k] = bkr_open((int)k + 1, MIDAIR_ROLE_CREW);
            if (!D->bc[k]) {
                if (D->lock_ok[k] || !D->lock_warned[k])     /* once per outage, not once a second */
                    mlog(MLOG_WARN, "F%u: lockoutd does not answer the crew connection (%s)", k + 1,
                         errno ? strerror(errno) : "hello refused");
                D->lock_warned[k] = true;
                D->lock_ok[k] = false;
                continue;
            }
        }
        int rc = bkr_cmd(D->bc[k], BKR_CMD_STATUS, NULL, 0, &D->lock[k], sizeof D->lock[k]);
        if (rc != 0 && D->lock_ok[k])
            mlog(MLOG_WARN, "F%u: lockoutd status read failed (%d)", k + 1, rc);
        D->lock_ok[k] = rc == 0;
        if (rc == 0)
            D->lock_warned[k] = false;
        if (rc == IPC_ERR_LINK) {
            bkr_close(D->bc[k]);
            D->bc[k] = NULL;
        }
    }
    if (now >= D->bc_retry_ns)
        D->bc_retry_ns = now + 1000000000ull;
}

static void track_breaker(crewd_t *D, unsigned k, const midair_status *c)
{
    if (c && c->magic == MIDAIR_TABLE_MAGIC && c->trip_seq != D->trip_seq[k]) {
        D->trip_seq[k] = c->trip_seq;
        if (c->trip.trip) {
            struct timespec w;
            clock_gettime(CLOCK_REALTIME, &w);
            D->trip_ns[k] = mt_cycles_to_ns(c->trip_cycles);
            D->opened_ns[k] = 0;
            D->last_trip[k] = c->trip;
            D->last_trip_wall_ms[k] = (uint64_t)w.tv_sec * 1000ull + (uint64_t)w.tv_nsec / 1000000ull;
        }
    }
    if (!D->bk || D->bk->magic != MIDAIR_TABLE_MAGIC)
        return;
    uint8_t closed = 0, valid = 0;
    uint64_t rx = 0;
    for (int tries = 0; tries < 8; tries++) {
        uint32_t a = atomic_load_explicit(&D->bk->b[k].seq, memory_order_acquire);
        if (a & 1u)
            continue;
        closed = D->bk->b[k].closed;
        valid = D->bk->b[k].valid;
        rx = D->bk->b[k].rx_ns;
        atomic_thread_fence(memory_order_acquire);
        if (atomic_load_explicit(&D->bk->b[k].seq, memory_order_relaxed) == a)
            break;
    }
    if (!valid)
        return;
    if (D->brk_seen[k] && D->brk_closed[k] && !closed && !D->opened_ns[k])
        D->opened_ns[k] = rx;
    D->brk_closed[k] = closed;
    D->brk_seen[k] = true;
}

static void j_farend(jbuf *j, const crewd_t *D, unsigned k)
{
    if (!D->ft || D->ft->magic != MIDAIR_TABLE_MAGIC) {
        jp(j, "null");
        return;
    }
    md_farend fe;
    if (!mt_seq_read(&D->ft->f[k].seq, &fe, &D->ft->f[k].fe, sizeof fe)) {
        jp(j, "null");
        return;
    }
    jp(j, "[");
    for (unsigned i = 0; i < fe.n_nodes && i < MD_MAX_FAREND; i++) {
        jp(j, "%s{\"node\":%u,\"phases\":%u,\"present\":%u,\"fresh\":%s,\"age_ms\":%.1f,\"rms_v\":", i ? "," : "", i,
           fe.node[i].phases, fe.node[i].present, fe.node[i].fresh ? "true" : "false",
           (double)fe.node[i].age_us / 1000.0);
        j_floats(j, fe.node[i].rms_v, 3, "%.1f");
        jp(j, "}");
    }
    jp(j, "]");
}

static size_t build_state(crewd_t *D, char *buf, size_t cap, uint64_t now)
{
    static midair_status c;
    static char fj[8192];
    jbuf j = { buf, cap, 0, false };
    struct timespec wall;
    clock_gettime(CLOCK_REALTIME, &wall);
    bool any_lock = false;
    for (unsigned k = 0; k < D->n; k++)
        any_lock |= D->lock_ok[k];
    uint64_t edged_hb = D->ft && D->ft->magic == MIDAIR_TABLE_MAGIC ? atomic_load(&D->ft->heartbeat_ns) : 0;
    jp(&j, "{\"type\":\"state\",\"seq\":%llu,\"wall_ms\":%llu,\"lockoutd\":%s,\"edged_age_ms\":%.1f,"
           "\"events_version\":%u,\"feeders\":[",
       (unsigned long long)++D->seq,
       (unsigned long long)wall.tv_sec * 1000ull + (unsigned long long)wall.tv_nsec / 1000000ull,
       any_lock ? "true" : "false", edged_hb && now > edged_hb ? (double)(now - edged_hb) / 1e6 : -1.0,
       D->events_version);
    for (unsigned k = 0; k < D->n; k++) {
        bool have = D->st[k] && D->st[k]->magic == MIDAIR_TABLE_MAGIC && mt_seq_read(&D->st[k]->seq, &c, D->st[k],
                                                                                       sizeof c);
        track_breaker(D, k, have ? &c : NULL);
        int fl = cw_state_feeder_json(fj, sizeof fj, (int)k + 1, have ? &c : NULL, now);
        jp(&j, "%s{\"feeder\":%u,\"relay\":%s,\"lock\":", k ? "," : "", k + 1, fl > 0 ? fj : "null");
        if (D->lock_ok[k]) {
            const midair_bkr_status *L = &D->lock[k];
            jp(&j, "{\"state\":\"%s\",\"blind\":%s,\"breaker_closed\":%s,\"breaker_healthy\":%s,\"tokens\":%u,"
                   "\"linecheck_pass\":%s,\"cause\":%u,\"phases\":%u,\"fire_season\":%s,\"span_hint\":%d,"
                   "\"evidence_id\":%u,\"since_ms\":%llu,\"blind_ms_total\":%llu,\"trips\":%u,\"closes\":%u}",
               lock_name(L->state), L->blind ? "true" : "false", L->breaker_closed ? "true" : "false",
               L->breaker_healthy ? "true" : "false", L->tokens, L->linecheck_pass ? "true" : "false", L->cause,
               L->phases, L->fire_season ? "true" : "false", L->span_hint, L->evidence_id,
               (unsigned long long)(L->since_ns / 1000000ull), (unsigned long long)L->blind_ms_total, L->trips,
               L->closes);
        } else
            jp(&j, "null");
        jp(&j, ",\"farend\":");
        j_farend(&j, D, k);
        jp(&j, ",\"last_trip\":");
        if (D->last_trip[k].trip) {
            j_decision(&j, &D->last_trip[k]);
            jp(&j, ",\"last_trip_wall_ms\":%llu", (unsigned long long)D->last_trip_wall_ms[k]);
        } else
            jp(&j, "null,\"last_trip_wall_ms\":null");
        jp(&j, ",\"timing\":{\"trip_mono_ms\":");
        if (D->trip_ns[k])
            jp(&j, "%.3f", (double)D->trip_ns[k] / 1e6);
        else
            jp(&j, "null");
        jp(&j, ",\"breaker_open_after_trip_ms\":");
        if (D->trip_ns[k] && D->opened_ns[k] >= D->trip_ns[k])
            jp(&j, "%.3f", (double)(D->opened_ns[k] - D->trip_ns[k]) / 1e6);
        else
            jp(&j, "null");
        jp(&j, "}}");
    }
    jp(&j, "],\"labels\":%s}", D->labels_n ? D->labels_json : "null");
    return j.bad ? 0 : j.n;
}

static size_t build_wave(const crewd_t *D, unsigned k, char *buf, size_t cap)
{
    static midair_sample s[WAVE_SAMPLES];
    const midair_ring *r = D->ring[k];
    if (!r || !midair_ring_valid(r))
        return 0;
    uint64_t h = atomic_load_explicit(&((midair_ring *)r)->head, memory_order_acquire);
    if (h < WAVE_SAMPLES + 2)
        return 0;
    uint64_t from = h - 2 - WAVE_SAMPLES;      /* stay clear of the slot the writer is filling */
    for (unsigned i = 0; i < WAVE_SAMPLES; i++)
        s[i] = r->s[(from + i) & MIDAIR_RING_MASK];
    jbuf j = { buf, cap, 0, false };
    jp(&j, "{\"type\":\"wave\",\"feeder\":%u,\"fs\":%u,\"end\":%llu,\"i_scale\":0.001,\"v_scale\":0.01,\"ch\":{", k + 1,
       4000u / WAVE_DECIM, (unsigned long long)(from + WAVE_SAMPLES));
    static const char *CH[6] = { "ia", "ib", "ic", "va", "vb", "vc" };
    static const int IDX[6] = { 0, 1, 2, 4, 5, 6 };
    for (int c = 0; c < 6; c++) {
        jp(&j, "%s\"%s\":[", c ? "," : "", CH[c]);
        for (unsigned i = 0; i < WAVE_SAMPLES; i += WAVE_DECIM)
            jp(&j, "%s%d", i ? "," : "", s[i].v[IDX[c]]);
        jp(&j, "]");
    }
    jp(&j, "}}");
    return j.bad ? 0 : j.n;
}

/* ---------------- labels and events ---------------- */

static void load_labels(crewd_t *D)
{
    struct stat sb;
    if (!D->labels_path || stat(D->labels_path, &sb) != 0) {
        D->labels_n = 0;
        return;
    }
    if (sb.st_mtime == D->labels_mtime && sb.st_size == D->labels_size && D->labels_n)
        return;
    int fd = open(D->labels_path, O_RDONLY);
    if (fd < 0)
        return;
    static char tmp[LABELS_CAP];
    size_t got = 0;
    for (;;) {
        ssize_t n = read(fd, tmp + got, sizeof tmp - 1 - got);
        if (n <= 0)
            break;
        got += (size_t)n;
        if (got == sizeof tmp - 1)
            break;
    }
    close(fd);
    if (got >= sizeof tmp - 1)
        return;                                 /* too big to be the labeller's file */
    while (got && (tmp[got - 1] == '\n' || tmp[got - 1] == ' '))
        got--;
    if (got < 2 || tmp[0] != '{' || tmp[got - 1] != '}')
        return;                                 /* not a whole labels object: keep the last good one */
    memcpy(D->labels_json, tmp, got);
    D->labels_json[got] = '\0';
    D->labels_n = got;
    D->labels_mtime = sb.st_mtime;
    D->labels_size = sb.st_size;
}

static int cmp_desc(const void *a, const void *b)
{
    return strcmp(*(const char *const *)b, *(const char *const *)a);
}

static void scan_events(crewd_t *D)
{
    static char names[MAX_EVENTS][64];         /* "<dir name>|<feeder>" */
    static char *ptr[MAX_EVENTS];
    static char body[EVENTS_CAP];
    unsigned m = 0;
    if (D->events)
        for (unsigned k = 0; k < D->n; k++) {
            char dir[512];
            snprintf(dir, sizeof dir, "%s/F%u", D->events, k + 1);
            DIR *d = opendir(dir);
            if (!d)
                continue;
            struct dirent *e;
            while ((e = readdir(d)) != NULL) {
                char p[64];
                if (e->d_name[0] == '.' || strlen(e->d_name) >= 48)
                    continue;
                snprintf(p, sizeof p, "/%.47s", e->d_name);
                if (!cw_path_ok(p))
                    continue;
                unsigned slot = m;
                if (m == MAX_EVENTS) {
                    /* full: the oldest name (they start with the time) gives way to a newer one */
                    slot = 0;
                    for (unsigned i = 1; i < m; i++)
                        if (strcmp(names[i], names[slot]) < 0)
                            slot = i;
                    if (strcmp(e->d_name, names[slot]) <= 0)
                        continue;
                } else
                    m++;
                snprintf(names[slot], sizeof names[slot], "%.47s|%u", e->d_name, k + 1);
            }
            closedir(d);
        }
    for (unsigned i = 0; i < m; i++)
        ptr[i] = names[i];
    qsort(ptr, m, sizeof ptr[0], cmp_desc);    /* newest first */
    jbuf j = { body, sizeof body, 0, false };
    for (unsigned i = 0; i < m; i++) {
        char nm[64];
        snprintf(nm, sizeof nm, "%s", ptr[i]);
        char *bar = strchr(nm, '|');
        if (!bar)
            continue;
        *bar = '\0';
        int feeder = atoi(bar + 1);
        const char *cause = strchr(nm, '_');
        jp(&j, "%s{\"feeder\":%d,\"dir\":\"F%d/%s\",\"time\":\"%.19s\",\"cause\":\"%s\"}", j.n ? "," : "", feeder,
           feeder, nm, nm, cause ? cause + 1 : "");
    }
    if (j.bad)
        return;
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < j.n; i++)
        h = (h ^ (uint8_t)body[i]) * 1099511628211ull;
    if (h == D->events_hash && D->events_n)
        return;
    D->events_hash = h;
    jbuf o = { D->events_json, sizeof D->events_json, 0, false };
    jp(&o, "{\"type\":\"events\",\"version\":%u,\"events\":[%s]}", D->events_version + 1, body);
    if (o.bad)
        return;
    D->events_version++;
    D->events_n = o.n;
}

/* ---------------- requests ---------------- */

static void ws_text(client *c, const char *s)
{
    ws_send(c, 1, s, strlen(s));
}

static void handle_close_request(crewd_t *D, client *c, const char *msg, uint64_t now)
{
    long feeder = 0, crew = 0;
    char pin[16];
    char out[640];
    if (!cw_json_int(msg, "feeder", &feeder) || !cw_json_int(msg, "crew", &crew) ||
        !cw_json_str(msg, "pin", pin, sizeof pin) || feeder < 1 || feeder > (long)D->n || crew < 0 ||
        crew > 0x7FFFFFFFL) {
        snprintf(out, sizeof out,
                 "{\"type\":\"close_result\",\"feeder\":%ld,\"result\":\"bad\",\"code\":%d,\"words\":\"%s\"}", feeder,
                 MIDAIR_REFUSE_BAD, cw_refusal_words(MIDAIR_REFUSE_BAD, 0));
        ws_text(c, out);
        return;
    }
    size_t pl = strlen(pin);
    bool digits = pl >= 4 && pl <= 8;
    for (size_t i = 0; i < pl; i++)
        digits &= pin[i] >= '0' && pin[i] <= '9';
    /* per screen: at most CLOSE_RATE_N requests in 10 s; for everyone: a pause after repeated wrong PINs */
    unsigned recent = 0;
    for (int i = 0; i < CLOSE_RATE_N; i++)
        recent += c->close_t[i] && now - c->close_t[i] < 10000000000ull;
    const char *crewd_refusal = NULL;
    if (!digits)
        crewd_refusal = "Refused: a PIN is 4 to 8 digits.";
    else if (recent >= CLOSE_RATE_N)
        crewd_refusal = "Refused: too many requests from this screen. Wait 10 seconds.";
    else if (now < D->pin_block_until)
        crewd_refusal = "Refused: too many wrong PINs. Close requests are paused for a minute.";
    if (crewd_refusal) {
        snprintf(out, sizeof out,
                 "{\"type\":\"close_result\",\"feeder\":%ld,\"crew\":%ld,\"result\":\"crewd\",\"code\":0,"
                 "\"words\":\"%s\"}",
                 feeder, crew, crewd_refusal);
        ws_text(c, out);
        mlog(MLOG_NOTICE, "F%ld close request by crew %ld not forwarded: %s", feeder, crew, crewd_refusal);
        return;
    }
    int oldest = 0;
    for (int i = 1; i < CLOSE_RATE_N; i++)
        if (c->close_t[i] < c->close_t[oldest])
            oldest = i;
    c->close_t[oldest] = now;
    midair_close_msg m;
    memset(&m, 0, sizeof m);
    m.feeder = (uint8_t)feeder;
    m.crew_id = (uint32_t)crew;
    m.pin_hash = midair_pin_hash(m.crew_id, pin);
    memset(pin, 0, sizeof pin);
    midair_reply r;
    memset(&r, 0, sizeof r);
    int rc = IPC_ERR_LINK;
    if (!D->bc[feeder - 1])
        D->bc[feeder - 1] = bkr_open((int)feeder, MIDAIR_ROLE_CREW);
    if (D->bc[feeder - 1]) {
        rc = bkr_cmd(D->bc[feeder - 1], BKR_CMD_CLOSE_REQUEST, &m, sizeof m, &r, sizeof r);
        if (rc == IPC_ERR_LINK) {
            bkr_close(D->bc[feeder - 1]);
            D->bc[feeder - 1] = NULL;
        }
    }
    if (rc == MIDAIR_REFUSE_PIN) {
        int o = 0;
        for (int i = 1; i < PIN_FAIL_N; i++)
            if (D->pin_fail[i] < D->pin_fail[o])
                o = i;
        D->pin_fail[o] = now;
        unsigned n = 0;
        for (int i = 0; i < PIN_FAIL_N; i++)
            n += D->pin_fail[i] && now - D->pin_fail[i] < 60000000000ull;
        if (n >= PIN_FAIL_N) {
            D->pin_block_until = now + 60000000000ull;
            mlog(MLOG_WARN, "%u wrong PINs in a minute: close requests paused", n);
        }
    }
    snprintf(out, sizeof out,
             "{\"type\":\"close_result\",\"feeder\":%ld,\"crew\":%ld,\"result\":\"%s\",\"code\":%d,\"state\":\"%s\","
             "\"words\":\"%s\"}",
             feeder, crew, cw_refusal_name(rc), rc, rc == IPC_ERR_LINK ? "unknown" : lock_name(r.state),
             cw_refusal_words(rc, r.state));
    ws_text(c, out);
    char ev[200];
    snprintf(ev, sizeof ev, "{\"event\":\"close_request\",\"feeder\":%ld,\"crew\":%ld,\"result\":\"%s\"}", feeder, crew,
             cw_refusal_name(rc));
    printf("%s\n", ev);
    fflush(stdout);
    mlog_event(ev);
}

static void handle_ws_message(crewd_t *D, client *c, char *msg, uint64_t now)
{
    char type[24];
    if (!cw_json_str(msg, "type", type, sizeof type))
        return;
    if (!strcmp(type, "watch")) {
        long f = 0;
        if (cw_json_int(msg, "feeder", &f) && f >= 0 && f <= (long)D->n)
            c->watch = (int)f;
    } else if (!strcmp(type, "close"))
        handle_close_request(D, c, msg, now);
}

static void handle_ws_input(crewd_t *D, client *c, uint64_t now)
{
    size_t used = 0;
    for (;;) {
        cw_frame f;
        long n = cw_ws_parse(c->in + used, c->in_n - used, IN_CAP - 16, &f);
        if (n == 0)
            break;
        if (n < 0 || !f.fin) {
            uint8_t code[2] = { 0x03, 0xEA };   /* 1002 protocol error */
            ws_send(c, 8, code, 2);
            c->close_after = true;
            c->in_n = 0;
            return;
        }
        used += (size_t)n;
        if (f.opcode == 1) {
            char msg[IN_CAP];
            size_t l = f.len < sizeof msg - 1 ? f.len : sizeof msg - 1;
            memcpy(msg, f.payload, l);
            msg[l] = '\0';
            handle_ws_message(D, c, msg, now);
        } else if (f.opcode == 8) {
            ws_send(c, 8, f.payload, f.len >= 2 ? 2 : 0);
            c->close_after = true;
        } else if (f.opcode == 9)
            ws_send(c, 10, f.payload, f.len);
    }
    memmove(c->in, c->in + used, c->in_n - used);
    c->in_n -= used;
}

static bool header_has(const char *req, const char *name, const char *value)
{
    size_t nl = strlen(name);
    for (const char *p = strstr(req, "\r\n"); p && p[2]; p = strstr(p + 2, "\r\n")) {
        const char *l = p + 2;
        if (!strncasecmp(l, name, nl) && l[nl] == ':') {
            const char *v = l + nl + 1;
            const char *e = strstr(v, "\r\n");
            size_t vl = e ? (size_t)(e - v) : strlen(v);
            char tmp[256];
            if (vl >= sizeof tmp)
                return false;
            memcpy(tmp, v, vl);
            tmp[vl] = '\0';
            if (!value)
                return true;
            for (char *q = tmp; *q; q++)
                if (!strncasecmp(q, value, strlen(value)))
                    return true;
        }
    }
    return false;
}

static bool header_get(const char *req, const char *name, char *out, size_t cap)
{
    size_t nl = strlen(name);
    for (const char *p = strstr(req, "\r\n"); p && p[2]; p = strstr(p + 2, "\r\n")) {
        const char *l = p + 2;
        if (!strncasecmp(l, name, nl) && l[nl] == ':') {
            const char *v = l + nl + 1;
            while (*v == ' ')
                v++;
            const char *e = strstr(v, "\r\n");
            size_t vl = e ? (size_t)(e - v) : strlen(v);
            while (vl && v[vl - 1] == ' ')
                vl--;
            if (vl == 0 || vl >= cap)
                return false;
            memcpy(out, v, vl);
            out[vl] = '\0';
            return true;
        }
    }
    return false;
}

static void handle_http(crewd_t *D, client *c, uint64_t now)
{
    c->in[c->in_n < IN_CAP ? c->in_n : IN_CAP - 1] = '\0';
    char *req = (char *)c->in;
    char *end = strstr(req, "\r\n\r\n");
    if (!end) {
        if (c->in_n >= IN_CAP - 1)
            http_error(c, 413, "Request Too Large");
        return;
    }
    end[2] = '\0';      /* keep the last header's CRLF for header_has */
    char method[8], target[256], version[16];
    if (sscanf(req, "%7s %255s %15s", method, target, version) != 3 || strncmp(version, "HTTP/1.", 7)) {
        http_error(c, 400, "Bad Request");
        return;
    }
    bool head = !strcmp(method, "HEAD");
    if (strcmp(method, "GET") && !head) {
        http_error(c, 405, "Method Not Allowed");
        return;
    }
    char *q = strchr(target, '?');
    if (q)
        *q = '\0';
    if (!cw_path_ok(target)) {
        http_error(c, 403, "Forbidden");
        return;
    }
    c->in_n = 0;
    if (!strcmp(target, "/ws")) {
        char key[64];
        if (!header_has(req, "Upgrade", "websocket") || !header_get(req, "Sec-WebSocket-Key", key, sizeof key) ||
            !header_has(req, "Sec-WebSocket-Version", "13")) {
            http_error(c, 426, "Upgrade Required");
            return;
        }
        char acc[29];
        cw_ws_accept(key, acc);
        char h[256];
        int n = snprintf(h, sizeof h,
                         "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                         "Sec-WebSocket-Accept: %s\r\n\r\n",
                         acc);
        cl_put(c, h, (size_t)n);
        c->kind = CL_WS;
        char hello[160];
        snprintf(hello, sizeof hello, "{\"type\":\"hello\",\"feeders\":%u,\"tick_ms\":100,\"wave_ms\":%u}", D->n,
                 WAVE_SAMPLES / 4u);
        ws_text(c, hello);
        if (D->events_n && ws_send(c, 1, D->events_json, D->events_n))
            c->events_sent = D->events_version;
        (void)now;
        return;
    }
    if (!strcmp(target, "/fault/null") && fault_enabled()) {
        /* fault campaign only (MIDAIR_FAULT_HOOKS builds): a handler bug that dereferences NULL */
        mlog(MLOG_ERR, "fault hook: null dereference in an HTTP handler");
        volatile int *volatile p = NULL;
        *p = 1;
    }
    if (!strcmp(target, "/api/state")) {
        static char st[STATE_CAP];
        size_t n = build_state(D, st, sizeof st, mt_now_ns());
        if (!n) {
            http_error(c, 500, "State Too Large");
            return;
        }
        char h[256];
        int hl = snprintf(h, sizeof h,
                          "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: %zu\r\n"
                          "Cache-Control: no-store\r\nConnection: close\r\n\r\n",
                          n);
        cl_put(c, h, (size_t)hl);
        if (!head && !cl_put(c, st, n)) {
            cl_reset(c);
            return;
        }
        c->close_after = true;
        return;
    }
    if (!strcmp(target, "/api/events")) {
        if (!D->events_n)
            http_reply(c, 200, "OK", "application/json", "{\"type\":\"events\",\"version\":0,\"events\":[]}");
        else {
            char h[256];
            int hl = snprintf(h, sizeof h,
                              "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: %zu\r\n"
                              "Cache-Control: no-store\r\nConnection: close\r\n\r\n",
                              D->events_n);
            cl_put(c, h, (size_t)hl);
            if (!head)
                cl_put(c, D->events_json, D->events_n);
            c->close_after = true;
        }
        return;
    }
    if (!strncmp(target, "/events/", 8)) {
        bool attach = strstr(target, ".cfg") || strstr(target, ".dat");
        if (!D->events || !serve_file(c, D->events, target + 7, head, attach))
            http_error(c, 404, "Not Found");
        return;
    }
    if (!strncmp(target, "/evidence/", 10)) {
        if (!D->evidence || !serve_file(c, D->evidence, target + 9, head, false))
            http_error(c, 404, "Not Found");
        return;
    }
    if (!strcmp(target, "/site.json") && D->site) {
        const char *slash = strrchr(D->site, '/');
        char dir[512];
        size_t dl = slash ? (size_t)(slash - D->site) : 1;
        snprintf(dir, sizeof dir, "%.*s", (int)dl, slash ? D->site : ".");
        char rel[256];
        snprintf(rel, sizeof rel, "/%s", slash ? slash + 1 : D->site);
        if (!serve_file(c, dir, rel, head, false))
            http_error(c, 404, "Not Found");
        return;
    }
    char rel[300];
    size_t tl = strlen(target);
    snprintf(rel, sizeof rel, "%s%s", target, target[tl - 1] == '/' ? "index.html" : "");
    if (serve_file(c, D->www, rel, head, false))
        return;
    const char *last = strrchr(target, '/');
    if (!strchr(last, '.') && serve_file(c, D->www, "/index.html", head, false))
        return;     /* a screen's address: the single-page app handles it */
    http_error(c, 404, "Not Found");
}

/* ---------------- selftest ---------------- */

static int selftest(void)
{
    int fails = 0;
#define CHECK(c, ...)                                   \
    do {                                                \
        if (!(c)) {                                     \
            fails++;                                    \
            printf("FAIL %s:%d ", __FILE__, __LINE__);  \
            printf(__VA_ARGS__);                        \
            printf("\n");                               \
        }                                               \
    } while (0)
    uint8_t d[20];
    char hex[41];
    static const struct { const char *in, *out; } SHA[] = {
        { "", "da39a3ee5e6b4b0d3255bfef95601890afd80709" },
        { "abc", "a9993e364706816aba3e25717850c26c9cd0d89d" },
        { "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", "84983e441c3bd26ebaae4aa1f95129e5e54670f1" },
    };
    for (size_t t = 0; t < 3; t++) {
        cw_sha1(SHA[t].in, strlen(SHA[t].in), d);
        for (int i = 0; i < 20; i++)
            snprintf(hex + 2 * i, 3, "%02x", d[i]);
        CHECK(!strcmp(hex, SHA[t].out), "sha1(%s) = %s", SHA[t].in, hex);
    }
    char b64[16];
    cw_base64((const uint8_t *)"foob", 4, b64);
    CHECK(!strcmp(b64, "Zm9vYg=="), "base64 %s", b64);
    char acc[29];
    cw_ws_accept("dGhlIHNhbXBsZSBub25jZQ==", acc);     /* RFC 6455 section 1.3 */
    CHECK(!strcmp(acc, "s3pPLMBiTxaQ9kYGzzhZRbK+xOo="), "accept %s", acc);
    uint8_t h[10];
    CHECK(cw_ws_header(h, 1, 5) == 2 && h[0] == 0x81 && h[1] == 5, "short header");
    CHECK(cw_ws_header(h, 1, 300) == 4 && h[1] == 126 && h[2] == 1 && h[3] == 44, "16-bit header");
    CHECK(cw_ws_header(h, 2, 70000) == 10 && h[1] == 127 && h[7] == 1 && h[8] == 0x11 && h[9] == 0x70, "64-bit header");
    uint8_t fr[] = { 0x81, 0x85, 0x37, 0xfa, 0x21, 0x3d, 0x7f, 0x9f, 0x4d, 0x51, 0x58 };   /* RFC 6455 5.7 */
    cw_frame f;
    CHECK(cw_ws_parse(fr, 5, 100, &f) == 0, "partial frame not waited for");
    CHECK(cw_ws_parse(fr, sizeof fr, 100, &f) == (long)sizeof fr && f.opcode == 1 && f.len == 5 &&
              !memcmp(f.payload, "Hello", 5), "masked Hello");
    uint8_t unmasked[] = { 0x81, 0x05, 'H', 'e', 'l', 'l', 'o' };
    CHECK(cw_ws_parse(unmasked, sizeof unmasked, 100, &f) == -1, "unmasked client frame accepted");
    uint8_t big[] = { 0x81, 0xFE, 0x10, 0x00, 0, 0, 0, 0 };
    CHECK(cw_ws_parse(big, sizeof big, 100, &f) == -1, "oversized frame accepted");
    uint8_t ping[] = { 0x09, 0x80, 0, 0, 0, 0 };
    CHECK(cw_ws_parse(ping, sizeof ping, 100, &f) == -1, "fragmented control frame accepted");
    CHECK(cw_path_ok("/") && cw_path_ok("/assets/index-1a2b.js") && cw_path_ok("/events/F1/2026_break/record.cfg"),
          "good paths refused");
    static const char *BAD[] = { "", "x", "/../etc/passwd", "/a/../b", "/.git/config", "//etc", "/a b", "/a%2e%2e",
                                 "/a\\b", "/a/.hidden" };
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++)
        CHECK(!cw_path_ok(BAD[i]), "bad path accepted: %s", BAD[i]);
    CHECK(!strcmp(cw_mime("/a.js"), "text/javascript; charset=utf-8") &&
              !strcmp(cw_mime("/x.v1/file"), "application/octet-stream"), "mime");
    char s[16];
    long v;
    const char *msg = "{\"type\":\"close\",\"feeder\":2,\"crew\":101,\"pin\":\"1234\"}";
    CHECK(cw_json_str(msg, "type", s, sizeof s) && !strcmp(s, "close"), "type");
    CHECK(cw_json_int(msg, "feeder", &v) && v == 2 && cw_json_int(msg, "crew", &v) && v == 101, "ints");
    CHECK(cw_json_str(msg, "pin", s, sizeof s) && !strcmp(s, "1234"), "pin");
    CHECK(!cw_json_str("{\"pin\":\"12\\\"34\"}", "pin", s, sizeof s), "escaped string accepted");
    CHECK(!cw_json_str("{\"pin\":\"1234567890123456789\"}", "pin", s, sizeof s), "long string accepted");
    CHECK(!cw_json_int("{\"feeder\":\"2\"}", "feeder", &v), "string as int accepted");
    static const int CODES[] = { 0, MIDAIR_REFUSE_ROLE, MIDAIR_REFUSE_STATE, MIDAIR_REFUSE_TOKENS,
                                 MIDAIR_REFUSE_LINECHECK, MIDAIR_REFUSE_BLIND, MIDAIR_REFUSE_FEEDER,
                                 MIDAIR_REFUSE_STORAGE, MIDAIR_REFUSE_BAD, MIDAIR_REFUSE_PIN, MIDAIR_REFUSE_BREAKER,
                                 IPC_ERR_LINK };
    for (size_t i = 0; i < sizeof CODES / sizeof CODES[0]; i++) {
        CHECK(strcmp(cw_refusal_name(CODES[i]), "other") != 0, "code %d has no name", CODES[i]);
        CHECK(strlen(cw_refusal_words(CODES[i], 0)) > 10 && !strchr(cw_refusal_words(CODES[i], 0), '"'),
              "code %d has no words", CODES[i]);
    }
    CHECK(strstr(cw_refusal_words(MIDAIR_REFUSE_LINECHECK, BKR_ST_CLOSE_PENDING_TEST), "running"),
          "pending line check words");
    /* a feeder's state as JSON */
    static midair_status st;
    memset(&st, 0, sizeof st);
    static char js[8192];
    CHECK(cw_state_feeder_json(js, sizeof js, 1, NULL, 0) == 4 && !strcmp(js, "null"), "missing block");
    st.magic = MIDAIR_TABLE_MAGIC;
    st.state = MD_ST_TRIPPED;
    st.heartbeat_ns = 1000;
    st.i_rms[1] = 123.4f;
    st.trip.trip = true;
    st.trip.cause = MD_CAUSE_BREAK_FAREND;
    st.trip.phases = MD_PH_B;
    st.trip.sample_event = 4000;
    st.trip.sample_decision = 4060;
    st.trip.path = 1u | 4u;
    st.features[7] = -0.61f;
    int n = cw_state_feeder_json(js, sizeof js, 3, &st, 2000000);
    CHECK(n > 0 && strstr(js, "\"feeder\":3") && strstr(js, "\"state\":\"tripped\"") &&
              strstr(js, "\"cause\":\"break_farend\"") && strstr(js, "\"decision_ms\":15.00") &&
              strstr(js, "-0.6100") && strstr(js, "\"alive\":true"), "feeder json: %s", js);
    int depth = 0;
    for (const char *p = js; *p; p++)
        depth += (*p == '{' || *p == '[') - (*p == '}' || *p == ']');
    CHECK(depth == 0, "unbalanced json");
    CHECK(cw_state_feeder_json(js, 64, 3, &st, 2000000) == -1, "overflow not refused");
    printf("crewd selftest: %s\n", fails ? "FAIL" : "pass");
    return fails ? 1 : 0;
#undef CHECK
}

/* ---------------- main ---------------- */

static int listen_on(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, (struct sockaddr *)&a, sizeof a) != 0 || listen(fd, 16) != 0) {
        close(fd);
        return -1;
    }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    return fd;
}

static void pump_file(client *c)
{
    while (c->file_fd >= 0 && c->file_left && cl_space(c) >= 16384) {
        uint8_t buf[16384];
        size_t want = c->file_left < sizeof buf ? (size_t)c->file_left : sizeof buf;
        ssize_t r = read(c->file_fd, buf, want);
        if (r <= 0) {
            c->file_left = 0;
            break;
        }
        cl_put(c, buf, (size_t)r);
        c->file_left -= (uint64_t)r;
    }
    if (c->file_fd >= 0 && !c->file_left) {
        close(c->file_fd);
        c->file_fd = -1;
    }
}

int crewd_main(int argc, char **argv)
{
    mlog_init("crewd");
    static crewd_t D;
    memset(&D, 0, sizeof D);
    D.www = "hmi/dist";
    D.port = 8080;
    D.events = NULL;
    D.labels_path = NULL;
    double duration = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--selftest"))
            return selftest();
        if (!strcmp(argv[i], "--feeders") && i + 1 < argc)
            D.n = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--www") && i + 1 < argc)
            D.www = argv[++i];
        else if (!strcmp(argv[i], "--port") && i + 1 < argc)
            D.port = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--events") && i + 1 < argc)
            D.events = argv[++i];
        else if (!strcmp(argv[i], "--labels") && i + 1 < argc)
            D.labels_path = argv[++i];
        else if (!strcmp(argv[i], "--evidence") && i + 1 < argc)
            D.evidence = argv[++i];
        else if (!strcmp(argv[i], "--site") && i + 1 < argc)
            D.site = argv[++i];
        else if (!strcmp(argv[i], "--duration") && i + 1 < argc)
            duration = atof(argv[++i]);
        else {
            fprintf(stderr, "usage: crewd --feeders N [--www DIR] [--port 8080] [--events DIR] [--labels FILE]"
                            " [--evidence DIR] [--site FILE] [--duration S] | --selftest\n");
            return 2;
        }
    }
    if (D.n < 1 || D.n > MIDAIR_MAX_FEEDERS || D.port < 1 || D.port > 65535) {
        mlog(MLOG_ERR, "--feeders 1..%d and --port 1..65535 required", MIDAIR_MAX_FEEDERS);
        return 2;
    }
    for (int i = 0; i < MAX_CLIENTS; i++) {
        D.cl[i].fd = -1;
        D.cl[i].file_fd = -1;
    }
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    D.lfd = listen_on(D.port);
    if (D.lfd < 0) {
        mlog(MLOG_ERR, "cannot listen on port %d: %s", D.port, strerror(errno));
        return 1;
    }
    rt_result rr = rt_setup(RT_PRIO_CREWD, RT_CORES_SERVICE);
    char dsc[96];
    mlog(MLOG_INFO, "%u feeders, http://*:%d/ from %s, %s", D.n, D.port, D.www, rt_describe(&rr, dsc, sizeof dsc));
    static char state[STATE_CAP], wave[WAVE_CAP];
    uint64_t t0 = mt_now_ns(), next_tick = t0, next_slow = t0, next_map = t0;
    while (!atomic_load(&g_stop)) {
        uint64_t now = mt_now_ns();
        if (now >= next_map) {
            /* the blocks belong to other processes: map them read-only in use, as they appear */
            for (unsigned k = 0; k < D.n; k++) {
                char nm[32];
                if (!D.st[k]) {
                    snprintf(nm, sizeof nm, "status_F%u", k + 1);
                    D.st[k] = midair_shm_map(nm, sizeof(midair_status), 0);
                }
                if (!D.ring[k]) {
                    snprintf(nm, sizeof nm, "ring_F%u", k + 1);
                    D.ring[k] = midair_shm_map(nm, sizeof(midair_ring), 0);
                }
            }
            if (!D.ft)
                D.ft = midair_shm_map("farend", sizeof(midair_farend_table), 0);
            if (!D.bk)
                D.bk = midair_shm_map("bkr", sizeof(midair_bkr_table), 0);
            next_map = now + 1000000000ull;
        }
        if (now >= next_slow) {
            load_labels(&D);
            scan_events(&D);
            next_slow = now + 1000000000ull;
        }
        if (now >= next_tick) {
            refresh_lock(&D, now);
            size_t sn = build_state(&D, state, sizeof state, now);
            for (unsigned w = 0; w <= D.n; w++) {
                bool wanted = false;
                for (int i = 0; i < MAX_CLIENTS; i++)
                    wanted |= D.cl[i].kind == CL_WS && D.cl[i].watch == (int)w && w > 0;
                size_t wn = wanted ? build_wave(&D, w - 1, wave, sizeof wave) : 0;
                for (int i = 0; i < MAX_CLIENTS && wn; i++)
                    if (D.cl[i].kind == CL_WS && D.cl[i].watch == (int)w && !D.cl[i].close_after)
                        ws_send(&D.cl[i], 1, wave, wn);
            }
            for (int i = 0; i < MAX_CLIENTS; i++) {
                client *c = &D.cl[i];
                if (c->kind != CL_WS || c->close_after)
                    continue;
                if (sn)
                    ws_send(c, 1, state, sn);
                if (D.events_n && c->events_sent != D.events_version && ws_send(c, 1, D.events_json, D.events_n))
                    c->events_sent = D.events_version;
                if (c->dropped_run > 50) {
                    mlog(MLOG_NOTICE, "a screen stopped reading for 5 s: disconnected");
                    cl_reset(c);
                }
            }
            next_tick += TICK_NS;
            if (now > next_tick + 10 * TICK_NS)
                next_tick = now + TICK_NS;
        }
        for (int i = 0; i < MAX_CLIENTS; i++)
            if (D.cl[i].kind == CL_HTTP && !D.cl[i].close_after && now - D.cl[i].t_open > 10000000000ull)
                cl_reset(&D.cl[i]);         /* no whole request in 10 s */
        if (duration > 0 && (double)(now - t0) / 1e9 >= duration)
            break;

        struct pollfd pf[MAX_CLIENTS + 1];
        int idx[MAX_CLIENTS + 1];
        int np = 0;
        int free_slots = 0;
        for (int i = 0; i < MAX_CLIENTS; i++)
            free_slots += D.cl[i].kind == CL_FREE;
        if (free_slots) {
            pf[np] = (struct pollfd){ D.lfd, POLLIN, 0 };
            idx[np++] = -1;
        }
        for (int i = 0; i < MAX_CLIENTS; i++) {
            client *c = &D.cl[i];
            if (c->kind == CL_FREE)
                continue;
            short ev = 0;
            if (!c->close_after)
                ev |= POLLIN;
            if (c->out_n || c->file_left)
                ev |= POLLOUT;
            pf[np] = (struct pollfd){ c->fd, ev, 0 };
            idx[np++] = i;
        }
        uint64_t wait_ns = next_tick > now ? next_tick - now : 0;
        int to = (int)(wait_ns / 1000000ull) + 1;
        int r = poll(pf, (nfds_t)np, to);
        if (r < 0 && errno != EINTR)
            break;
        now = mt_now_ns();
        for (int p = 0; p < np && r > 0; p++) {
            if (!pf[p].revents)
                continue;
            if (idx[p] < 0) {
                int fd = accept(D.lfd, NULL, NULL);
                if (fd < 0)
                    continue;
                int slot = -1;
                for (int i = 0; i < MAX_CLIENTS && slot < 0; i++)
                    if (D.cl[i].kind == CL_FREE)
                        slot = i;
                if (slot < 0) {
                    close(fd);
                    continue;
                }
                fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
                int one = 1;
                setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
                cl_reset(&D.cl[slot]);
                D.cl[slot].fd = fd;
                D.cl[slot].kind = CL_HTTP;
                D.cl[slot].t_open = now;
                continue;
            }
            client *c = &D.cl[idx[p]];
            if (pf[p].revents & (POLLERR | POLLNVAL)) {
                cl_reset(c);
                continue;
            }
            if (pf[p].revents & (POLLIN | POLLHUP)) {
                ssize_t n = read(c->fd, c->in + c->in_n, IN_CAP - 1 - c->in_n);
                if (n <= 0 && !(n < 0 && (errno == EAGAIN || errno == EINTR))) {
                    cl_reset(c);
                    continue;
                }
                if (n > 0) {
                    c->in_n += (size_t)n;
                    if (c->kind == CL_HTTP)
                        handle_http(&D, c, now);
                    else if (c->kind == CL_WS)
                        handle_ws_input(&D, c, now);
                    if (c->kind == CL_WS && c->in_n >= IN_CAP - 1) {
                        cl_reset(c);        /* a frame bigger than we accept */
                        continue;
                    }
                }
            }
            if (pf[p].revents & POLLOUT || c->out_n) {
                pump_file(c);
                while (c->out_n) {
                    ssize_t w = write(c->fd, c->out + c->out_head, c->out_n);
                    if (w <= 0)
                        break;
                    c->out_head += (size_t)w;
                    c->out_n -= (size_t)w;
                    if (!c->out_n)
                        c->out_head = 0;
                    pump_file(c);
                }
                if (!c->out_n && !c->file_left && c->close_after) {
                    /* half-close and drop what the client sent that we did not read, so the
                     * close does not turn into a reset that discards our reply */
                    shutdown(c->fd, SHUT_WR);
                    uint8_t junk[4096];
                    for (int k = 0; k < 16 && read(c->fd, junk, sizeof junk) > 0; k++) {
                    }
                    cl_reset(c);
                }
            }
        }
    }
    for (int i = 0; i < MAX_CLIENTS; i++)
        if (D.cl[i].kind != CL_FREE)
            cl_reset(&D.cl[i]);
    close(D.lfd);
    for (unsigned k = 0; k < D.n; k++)
        if (D.bc[k])
            bkr_close(D.bc[k]);
    mlog(MLOG_INFO, "stopping");
    return 0;
}
