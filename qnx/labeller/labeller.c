#include "labeller.h"

#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "fault.h"
#include "mlog.h"
#include "rt.h"
#include "shm.h"
#include "timeutil.h"

#define POLL_MS 50
#define JSON_CAP 65536
#define SPANS_TEXT_CAP 32768

/* ---------------- span tables ---------------- */

int lb_spans_parse(const char *text, lb_span *s, unsigned max)
{
    unsigned n = 0;
    const char *p = text;
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        char line[128];
        if (len >= sizeof line)
            return -1;
        memcpy(line, p, len);
        line[len] = '\0';
        p += len + (eol ? 1 : 0);
        char *q = line;
        while (*q == ' ' || *q == '\t' || *q == '\r')
            q++;
        if (*q == '\0' || *q == '#')
            continue;
        char name[64];
        int ph;
        float lost;
        char extra[2];
        if (sscanf(q, "%63s %d %f %1s", name, &ph, &lost, extra) != 3)
            return -1;
        if (n >= max || strlen(name) >= sizeof s[0].name || ph < 1 || ph > 3 || !(lost >= 0.0f && lost <= 1.0f))
            return -1;
        memcpy(s[n].name, name, strlen(name) + 1);
        s[n].phase = (uint8_t)ph;
        s[n].lost = lost;
        n++;
    }
    return (int)n;
}

int lb_spans_load(const char *path, lb_span *s, unsigned max)
{
    static char text[SPANS_TEXT_CAP];
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return errno == ENOENT ? -2 : -1;
    size_t got = 0;
    for (;;) {
        ssize_t r = read(fd, text + got, sizeof text - 1 - got);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            break;
        got += (size_t)r;
        if (got == sizeof text - 1) {
            close(fd);
            return -1;      /* bigger than any table we expect */
        }
    }
    close(fd);
    text[got] = '\0';
    return lb_spans_parse(text, s, max);
}

unsigned lb_rank_spans(const lb_span *s, unsigned n, uint8_t phases, float lost, int *top, unsigned k)
{
    unsigned m = 0;
    for (unsigned i = 0; i < n; i++) {
        if (!(phases & (1u << (s[i].phase - 1))))
            continue;
        float d = fabsf(s[i].lost - lost);
        /* insertion into the sorted top list; equal distance keeps table order */
        unsigned pos = m;
        while (pos > 0 && fabsf(s[top[pos - 1]].lost - lost) > d)
            pos--;
        if (pos >= k)
            continue;
        unsigned last = m < k ? m : k - 1;
        for (unsigned j = last; j > pos; j--)
            top[j] = top[j - 1];
        top[pos] = (int)i;
        if (m < k)
            m++;
    }
    return m;
}

/* ---------------- labelling ---------------- */

bool lb_label_status(lb_feeder *F, const midair_status *c)
{
    if (c->magic != MIDAIR_TABLE_MAGIC)
        return false;
    bool fresh = !F->seen_any || c->n_events != F->seen_events || c->trip_seq != F->seen_trips;
    F->seen_any = true;
    F->seen_events = c->n_events;
    F->seen_trips = c->trip_seq;
    if (!fresh || (c->n_events == 0 && c->trip_seq == 0))
        return false;          /* nothing new, or feederd has not seen an event yet */
    lb_label *L = &F->lab;
    uint32_t count = L->count;
    memset(L, 0, sizeof *L);
    L->count = count + 1;
    L->n_events = c->n_events;
    L->trip_seq = c->trip_seq;
    L->evidence_id = c->evidence_id;
    L->tripped = c->trip.trip;
    const md_decision *d = c->trip.trip ? &c->trip : &c->last_event;
    L->cause = d->cause;
    L->phases = d->phases;
    lb_infer(c->features, &L->out);
    if (L->out.cls == 0 && F->n_spans)
        L->n_top = lb_rank_spans(F->spans, F->n_spans, L->phases ? L->phases : MD_PH_ALL, L->out.lost_frac, L->top,
                                 LB_TOP_SPANS);
    F->labelled = true;
    if (L->tripped) {
        F->trip_lab = *L;
        F->have_trip = true;
    }
    return true;
}

#define PUT(...)                                                    \
    do {                                                            \
        int w_ = snprintf(buf + len, cap - len, __VA_ARGS__);       \
        if (w_ < 0 || (size_t)w_ >= cap - len)                      \
            return -1;                                              \
        len += (size_t)w_;                                          \
    } while (0)

static int put_label(char *buf, size_t cap, size_t *lenp, const lb_feeder *F, const lb_label *L)
{
    size_t len = *lenp;
    PUT(",\"count\":%u,\"n_events\":%u,\"trip_seq\":%u,\"evidence_id\":%u,\"tripped\":%s,\"cause\":\"%s\","
        "\"phases\":%u,\"label\":\"%s\",\"probabilities\":{",
        L->count, L->n_events, L->trip_seq, L->evidence_id, L->tripped ? "true" : "false",
        md_cause_name(L->cause), L->phases, lb_class_name(L->out.cls));
    for (int k = 0; k < lb_n_classes(); k++)
        PUT("%s\"%s\":%.4f", k ? "," : "", lb_class_name(k), (double)L->out.prob[k]);
    PUT("},\"lost_frac\":%.4f,\"likely_spans\":[", (double)L->out.lost_frac);
    for (unsigned j = 0; j < L->n_top; j++) {
        const lb_span *s = &F->spans[L->top[j]];
        PUT("%s{\"span\":\"%s\",\"phase\":\"%c\",\"lost_frac\":%.4f}", j ? "," : "", s->name,
            "ABC"[s->phase - 1], (double)s->lost);
    }
    PUT("]");
    *lenp = len;
    return 0;
}

int lb_json(const lb_feeder *fs, unsigned n, char *buf, size_t cap)
{
    size_t len = 0;
    PUT("{\"advice_only\":true,\"model\":\"%08x\",\"classes\":[", (unsigned)lb_model_id());
    for (int k = 0; k < lb_n_classes(); k++)
        PUT("%s\"%s\"", k ? "," : "", lb_class_name(k));
    PUT("],\"feeders\":[");
    for (unsigned i = 0; i < n; i++) {
        const lb_feeder *F = &fs[i];
        PUT("%s{\"feeder\":%d,\"span_table\":%s%s%s,\"labelled\":%s", i ? "," : "", F->feeder,
            F->spans_path ? "\"" : "", F->spans_path ? F->spans_path : "null", F->spans_path ? "\"" : "",
            F->labelled ? "true" : "false");
        if (F->labelled) {
            if (put_label(buf, cap, &len, F, &F->lab) < 0)
                return -1;
            PUT(",\"last_trip\":");
            if (F->have_trip) {
                PUT("{\"labelled\":true");
                if (put_label(buf, cap, &len, F, &F->trip_lab) < 0)
                    return -1;
                PUT("}");
            } else {
                PUT("null");
            }
        }
        PUT("}");
    }
    PUT("]}\n");
    return (int)len;
}

/* ---------------- equivalence vectors ---------------- */

static bool read_all(int fd, void *p, size_t n)
{
    size_t got = 0;
    while (got < n) {
        ssize_t r = read(fd, (char *)p + got, n - got);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            return false;
        got += (size_t)r;
    }
    return true;
}

int lb_check_vectors(const char *path)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        printf("{\"error\":\"cannot open %s\"}\n", path);
        return 2;
    }
    uint32_t hdr[6];
    if (!read_all(fd, hdr, sizeof hdr) || memcmp(hdr, "MLBV", 4) || hdr[1] != 1u || hdr[3] != (uint32_t)LB_IN ||
        hdr[4] != (uint32_t)LB_CLASSES) {
        close(fd);
        printf("{\"error\":\"%s is not a labeller vectors file for this build\"}\n", path);
        return 2;
    }
    if (hdr[5] != lb_model_id()) {
        close(fd);
        printf("{\"error\":\"vectors were made for model %08x, this build has %08x\"}\n", (unsigned)hdr[5],
               (unsigned)lb_model_id());
        return 2;
    }
    unsigned n = hdr[2], logits_same = 0, lost_same = 0, cls_same = 0;
    double prob_diff = 0.0;
    struct {
        float x[LB_IN], logits[LB_CLASSES], prob[LB_CLASSES], lost_raw;
    } rec;
    for (unsigned i = 0; i < n; i++) {
        if (!read_all(fd, &rec, sizeof rec)) {
            close(fd);
            printf("{\"error\":\"%s: short file at vector %u\"}\n", path, i);
            return 2;
        }
        lb_out o;
        lb_infer(rec.x, &o);
        logits_same += !memcmp(o.logits, rec.logits, sizeof o.logits);
        lost_same += !memcmp(&o.lost_raw, &rec.lost_raw, sizeof o.lost_raw);
        int best = 0;
        for (int k = 1; k < LB_CLASSES; k++)
            if (rec.logits[k] > rec.logits[best])
                best = k;
        cls_same += o.cls == best;
        for (int k = 0; k < LB_CLASSES; k++) {
            double d = fabs((double)o.prob[k] - (double)rec.prob[k]);
            if (d > prob_diff)
                prob_diff = d;
        }
    }
    close(fd);
    bool ok = logits_same == n && lost_same == n && cls_same == n && prob_diff < 1e-6;
    printf("{\"vectors\":%u,\"model\":\"%08x\",\"logits_bit_identical\":%u,\"lost_bit_identical\":%u,"
           "\"class_same\":%u,\"prob_max_abs_diff\":%.3g,\"pass\":%s}\n",
           n, (unsigned)lb_model_id(), logits_same, lost_same, cls_same, prob_diff, ok ? "true" : "false");
    return ok ? 0 : 1;
}

/* ---------------- process ---------------- */

static atomic_int g_stop;

static void on_sig(int s)
{
    (void)s;
    atomic_store(&g_stop, 1);
}

static int write_atomic(const char *path, const char *data, size_t n)
{
    char tmp[512];
    if ((size_t)snprintf(tmp, sizeof tmp, "%s.tmp", path) >= sizeof tmp)
        return -1;
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return -1;
    size_t done = 0;
    while (done < n) {
        ssize_t w = write(fd, data + done, n - done);
        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0) {
            close(fd);
            return -1;
        }
        done += (size_t)w;
    }
    if (fsync(fd) != 0 || close(fd) != 0)
        return -1;
    return rename(tmp, path);
}

static int mkdir_parent(const char *path)
{
    char tmp[512];
    snprintf(tmp, sizeof tmp, "%s", path);
    char *slash = strrchr(tmp, '/');
    if (!slash || slash == tmp)
        return 0;
    *slash = '\0';
    for (char *p = tmp + 1; *p; p++)
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST)
                return -1;
            *p = '/';
        }
    return mkdir(tmp, 0755) != 0 && errno != EEXIST ? -1 : 0;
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
    /* inference: finite, probabilities sum to one, argmax agrees */
    float x[LB_IN];
    for (int j = 0; j < LB_IN; j++)
        x[j] = (float)(j % 5) * 0.25f;
    lb_out o, o2;
    lb_infer(x, &o);
    lb_infer(x, &o2);
    CHECK(!memcmp(&o, &o2, sizeof o), "inference is not repeatable");
    float sum = 0;
    for (int k = 0; k < LB_CLASSES; k++) {
        CHECK(isfinite(o.logits[k]) && o.prob[k] >= 0.0f, "class %d not finite", k);
        sum += o.prob[k];
        CHECK(o.logits[k] <= o.logits[o.cls], "argmax wrong");
    }
    CHECK(fabsf(sum - 1.0f) < 1e-5f, "probabilities sum to %g", (double)sum);
    CHECK(o.lost_frac >= 0.0f && o.lost_frac <= 1.0f, "lost fraction %g", (double)o.lost_frac);

    /* span table: parse, refuse bad rows, rank on the event's phases */
    static lb_span sp[8];
    int n = lb_spans_parse("# comment\n a1 1 0.90\na2 1 0.50\nb1 2 0.52\na3 1 0.48\n\na4 1 0.10\n", sp, 8);
    CHECK(n == 5, "parsed %d rows", n);
    CHECK(lb_spans_parse("x 4 0.5\n", sp, 8) == -1, "phase 4 accepted");
    CHECK(lb_spans_parse("x 1 1.5\n", sp, 8) == -1, "fraction 1.5 accepted");
    CHECK(lb_spans_parse("x 1\n", sp, 8) == -1, "short row accepted");
    CHECK(lb_spans_parse("a 1 0.1\nb 1 0.2\n", sp, 1) == -1, "too many rows accepted");
    n = lb_spans_parse("a1 1 0.90\na2 1 0.50\nb1 2 0.52\na3 1 0.48\na4 1 0.05\n", sp, 8);
    int top[LB_TOP_SPANS];
    unsigned m = lb_rank_spans(sp, (unsigned)n, MD_PH_A, 0.5f, top, LB_TOP_SPANS);
    CHECK(m == 3 && top[0] == 1 && top[1] == 3 && top[2] == 0, "rank A: %u %d %d %d", m, top[0], top[1], top[2]);
    m = lb_rank_spans(sp, (unsigned)n, MD_PH_B, 0.5f, top, LB_TOP_SPANS);
    CHECK(m == 1 && top[0] == 2, "rank B: %u %d", m, top[0]);
    m = lb_rank_spans(sp, (unsigned)n, MD_PH_A | MD_PH_B, 0.51f, top, 2);
    CHECK(m == 2 && top[0] == 1 && top[1] == 2, "rank AB: %u %d %d", m, top[0], top[1]);

    /* status flow: no label before an event, one per new verdict */
    static lb_feeder F;
    static midair_status st;
    memset(&F, 0, sizeof F);
    memset(&st, 0, sizeof st);
    F.feeder = 1;
    F.n_spans = (unsigned)n;
    memcpy(F.spans, sp, sizeof sp);
    CHECK(!lb_label_status(&F, &st), "labelled a block without magic");
    st.magic = MIDAIR_TABLE_MAGIC;
    st.feeder = 1;
    CHECK(!lb_label_status(&F, &st), "labelled before any event");
    memcpy(st.features, x, sizeof x);
    st.n_events = 1;
    st.last_event.cause = MD_CAUSE_NONE;
    st.last_event.phases = MD_PH_A;
    CHECK(lb_label_status(&F, &st) && F.lab.count == 1 && !F.lab.tripped, "event not labelled");
    CHECK(!memcmp(&F.lab.out, &o, sizeof o), "label differs from direct inference");
    CHECK(!lb_label_status(&F, &st), "labelled the same verdict twice");
    st.trip_seq = 1;
    st.trip.trip = true;
    st.trip.cause = MD_CAUSE_BREAK_FAREND;
    st.trip.phases = MD_PH_A;
    st.n_events = 2;
    CHECK(lb_label_status(&F, &st) && F.lab.count == 2 && F.lab.tripped, "trip not labelled");
    CHECK(F.lab.out.cls != 0 || F.lab.n_top > 0, "break label without spans");
    static char js[JSON_CAP];
    int len = lb_json(&F, 1, js, sizeof js);
    CHECK(len > 0 && strstr(js, "\"advice_only\":true") && strstr(js, "\"feeder\":1") &&
              strstr(js, lb_class_name(F.lab.out.cls)) && strstr(js, "\"cause\":\"break_farend\""),
          "labels json: %s", js);
    CHECK(lb_json(&F, 1, js, 64) == -1, "json overflow not refused");
    /* a later event that is not a trip replaces the newest label but keeps the trip's */
    st.n_events = 3;
    st.trip.trip = false;
    CHECK(lb_label_status(&F, &st) && !F.lab.tripped && F.have_trip && F.trip_lab.tripped && F.trip_lab.count == 2,
          "trip label lost to a later event");
    len = lb_json(&F, 1, js, sizeof js);
    CHECK(len > 0 && strstr(js, "\"last_trip\":{\"labelled\":true"), "last trip missing from json: %s", js);
    /* feederd restarted: counters go back to zero and the next event is new */
    st.trip_seq = 0;
    st.trip.trip = false;
    st.n_events = 1;
    CHECK(lb_label_status(&F, &st) && F.lab.count == 4, "restart of feederd not seen");
    printf("labeller selftest: %s (model %08x)\n", fails ? "FAIL" : "pass", (unsigned)lb_model_id());
    return fails ? 1 : 0;
#undef CHECK
}

/* ---------------- main ---------------- */

int labeller_main(int argc, char **argv)
{
    mlog_init("labeller");
    static lb_feeder fs[MIDAIR_MAX_FEEDERS];
    static char json[JSON_CAP];
    const char *out = "evidence/labels.json";
    const char *span_arg[MIDAIR_MAX_FEEDERS] = { 0 };
    unsigned feeders = 0;
    double duration = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--selftest"))
            return selftest();
        if (!strcmp(argv[i], "--vectors") && i + 1 < argc)
            return lb_check_vectors(argv[i + 1]);
        if (!strcmp(argv[i], "--feeders") && i + 1 < argc)
            feeders = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--out") && i + 1 < argc)
            out = argv[++i];
        else if (!strcmp(argv[i], "--spans") && i + 1 < argc) {
            /* K:FILE, the span table of feeder K */
            const char *a = argv[++i];
            char *colon = strchr(a, ':');
            int k = atoi(a);
            if (!colon || k < 1 || k > MIDAIR_MAX_FEEDERS) {
                fprintf(stderr, "--spans K:FILE with K in 1..%d\n", MIDAIR_MAX_FEEDERS);
                return 2;
            }
            span_arg[k - 1] = colon + 1;
        } else if (!strcmp(argv[i], "--duration") && i + 1 < argc)
            duration = atof(argv[++i]);
        else {
            fprintf(stderr, "usage: labeller --feeders N [--out FILE] [--spans K:FILE]... [--duration S]"
                            " | --vectors FILE | --selftest\n");
            return 2;
        }
    }
    if (feeders < 1 || feeders > MIDAIR_MAX_FEEDERS) {
        mlog(MLOG_ERR, "--feeders 1..%d required", MIDAIR_MAX_FEEDERS);
        return 2;
    }
    for (unsigned k = 0; k < feeders; k++) {
        lb_feeder *F = &fs[k];
        F->feeder = (int)k + 1;
        if (span_arg[k]) {
            int n = lb_spans_load(span_arg[k], F->spans, LB_MAX_SPANS);
            if (n == -2) {
                mlog(MLOG_WARN, "F%u: no span table at %s: labels without likely spans", k + 1, span_arg[k]);
                continue;
            }
            if (n < 0) {
                mlog(MLOG_ERR, "F%u: span table %s unreadable or malformed", k + 1, span_arg[k]);
                return 1;
            }
            F->spans_path = span_arg[k];
            F->n_spans = (unsigned)n;
        }
    }
    if (mkdir_parent(out) != 0) {
        mlog(MLOG_ERR, "cannot create the directory of %s: %s", out, strerror(errno));
        return 1;
    }
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    rt_result rr = rt_setup(RT_PRIO_LABELLER, RT_CORES_SERVICE);
    char d[96];
    mlog(MLOG_INFO, "%u feeders -> %s, model %08x, %s", feeders, out, (unsigned)lb_model_id(),
         rt_describe(&rr, d, sizeof d));
    int len = lb_json(fs, feeders, json, sizeof json);
    if (len < 0 || write_atomic(out, json, (size_t)len) != 0)
        mlog(MLOG_WARN, "cannot write %s: %s", out, strerror(errno));
    struct timespec next;
    clock_gettime(CLOCK_MONOTONIC, &next);
    uint64_t t0 = mt_now_ns(), last_map_try = 0;
    while (!atomic_load(&g_stop)) {
        if (fault_armed("labeller_spin")) {
            /* fault campaign only: a bug that never returns, burning its CPU at its own priority */
            mlog(MLOG_ERR, "fault hook: infinite loop");
            for (volatile unsigned long spin = 0;; spin++) {
            }
        }
        bool changed = false;
        uint64_t now = mt_now_ns();
        for (unsigned k = 0; k < feeders; k++) {
            lb_feeder *F = &fs[k];
            if (!F->st) {
                if (now - last_map_try < 1000000000ull && last_map_try)
                    continue;
                char nm[32];
                snprintf(nm, sizeof nm, "status_F%u", k + 1);
                F->st = midair_shm_map(nm, sizeof(midair_status), 0);   /* feederd creates it */
                if (!F->st)
                    continue;
                mlog(MLOG_INFO, "F%u: reading feederd's status", k + 1);
            }
            static midair_status c;
            if (F->st->magic != MIDAIR_TABLE_MAGIC || !mt_seq_read(&F->st->seq, &c, F->st, sizeof c))
                continue;
            if (lb_label_status(F, &c)) {
                changed = true;
                const lb_label *L = &F->lab;
                char ev[256];
                snprintf(ev, sizeof ev,
                         "{\"event\":\"label\",\"feeder\":%u,\"n_events\":%u,\"tripped\":%s,\"label\":\"%s\","
                         "\"p\":%.3f,\"lost_frac\":%.3f,\"span\":\"%s\"}",
                         k + 1, L->n_events, L->tripped ? "true" : "false", lb_class_name(L->out.cls),
                         (double)L->out.prob[L->out.cls], (double)L->out.lost_frac,
                         L->n_top ? F->spans[L->top[0]].name : "");
                printf("%s\n", ev);
                fflush(stdout);
                mlog_event(ev);
            }
        }
        if (!last_map_try || now - last_map_try >= 1000000000ull)
            last_map_try = now;
        if (changed) {
            len = lb_json(fs, feeders, json, sizeof json);
            if (len < 0 || write_atomic(out, json, (size_t)len) != 0)
                mlog(MLOG_WARN, "cannot write %s: %s", out, strerror(errno));
        }
        if (duration > 0 && (double)(mt_now_ns() - t0) / 1e9 >= duration)
            break;
        mt_ts_add_ns(&next, POLL_MS * 1000000ll);
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL) == EINTR && !atomic_load(&g_stop)) {
        }
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        if (mt_ts_diff_ns(&ts, &next) > 1000000000ll)
            next = ts;
    }
    unsigned total = 0;
    for (unsigned k = 0; k < feeders; k++)
        total += fs[k].lab.count;
    mlog(MLOG_INFO, "stopping after %u labels", total);
    return 0;
}
