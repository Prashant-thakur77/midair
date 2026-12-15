/* soak: the detector soak (REQUIREMENTS, Evidence, host). One feeder engine runs without a
 * stop through hours of recorded switching and storm events, stitched one after
 * another with quiet stretches between them, and every trip is counted: none
 * of the events is a broken conductor or a fault, so every trip is false.
 *
 *   soak LIBRARY SETTINGS HOURS SEED MEAN_GAP_S
 *
 * LIBRARY (host/eval/soak.py) holds the far-end set-up and the clips: each
 * clip is a whole recorded scenario (4 kHz rows of Ia Ib Ic In Va Vb Vc Vn and
 * its far-end VPRES messages) with the length of its quiet head, a whole
 * number of cycles from before its event. The stream: a quiet stretch (the
 * next clip's quiet head, repeated, exponential length with mean MEAN_GAP_S),
 * then the clip, and so on. Where one clip ends and the next quiet stretch
 * begins the wave steps to another load, frequency and phase at once: harsher
 * than any real switching, and a trip there is counted like any other.
 *
 * After a trip the engine starts again (the breaker would be reclosed). The
 * engine is the same object code feederd runs; settings are the dev-tuned ones.
 * Prints one JSON object: samples, events, trips with where they happened,
 * the closest no-trip verdict per clip kind, engine time per sample and the
 * peak resident memory before and after. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "farend.h"
#include "feeder.h"
#include "replay.h"
#include "settings.h"

#define MAX_CLIPS 1024
#define MAX_KINDS 32
#define MAX_TRIPS 256
#define SEAM_MS 200u

typedef struct {
    uint32_t kind, n, quiet, nv;
    const int32_t *rows;      /* n x 8, in the mapped library */
    md_vpres_msg *v;          /* nv, t_ns from the clip's own start */
    uint32_t qv;              /* messages inside the quiet head */
    char name[48];
    uint8_t head[MD_MAX_FAREND], tail[MD_MAX_FAREND];
} clip;

static clip C[MAX_CLIPS];
static uint32_t n_clips, n_kinds;
static char kinds[MAX_KINDS][48];
static uint8_t start_mask[MD_MAX_FAREND];
static md_farend_cfg fecfg;

/* The library is mapped read-only, so parallel soaks share one copy of the
 * clip rows. Layout (little-endian, every block a multiple of 4 bytes):
 *   "MSK1" u32 n_clips u32 n_kinds, n_kinds x char[48] names,
 *   u8 n_nodes u8 phases[4] u8 pad[3] float v_thr[4] u8 start[4],
 *   per clip: u32 kind n quiet nv, char[48] name, u8 head[4] tail[4]
 *             (far-end phases present in the quiet head / at the end), int32 rows[n][8],
 *             nv x { u64 t_ns u8 node u8 present u8 pad[2] i32 rms_mv[3] } */
typedef struct {
    const uint8_t *p, *end;
} cursor;

static const void *take(cursor *k, size_t n)
{
    if ((size_t)(k->end - k->p) < n)
        return NULL;
    const void *r = k->p;
    k->p += n;
    return r;
}

static int load(const char *path)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    struct stat sb;
    if (fstat(fd, &sb) != 0 || sb.st_size < 12) {
        close(fd);
        return -1;
    }
    const uint8_t *base = mmap(NULL, (size_t)sb.st_size, PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (base == MAP_FAILED)
        return -1;
    cursor k = { base, base + sb.st_size };
    const char *magic = take(&k, 4);
    uint32_t hdr[2];
    const void *h0 = take(&k, sizeof hdr);
    if (!magic || memcmp(magic, "MSK1", 4) || !h0)
        return -1;
    memcpy(hdr, h0, sizeof hdr);
    if (hdr[0] > MAX_CLIPS || hdr[1] > MAX_KINDS)
        return -1;
    n_clips = hdr[0];
    n_kinds = hdr[1];
    for (uint32_t i = 0; i < n_kinds; i++) {
        const char *nm = take(&k, sizeof kinds[i]);
        if (!nm)
            return -1;
        memcpy(kinds[i], nm, sizeof kinds[i]);
        kinds[i][sizeof kinds[i] - 1] = '\0';
    }
    const uint8_t *fe = take(&k, 8);
    const void *vt = take(&k, sizeof(float) * MD_MAX_FAREND);
    const uint8_t *sm = take(&k, MD_MAX_FAREND);
    if (!fe || !vt || !sm || fe[0] > MD_MAX_FAREND)
        return -1;
    memcpy(start_mask, sm, MD_MAX_FAREND);
    fecfg.n_nodes = fe[0];
    memcpy(fecfg.phases, fe + 1, MD_MAX_FAREND);
    memcpy(fecfg.v_thr, vt, sizeof(float) * MD_MAX_FAREND);
    for (uint32_t i = 0; i < n_clips; i++) {
        clip *c = &C[i];
        uint32_t h[4];
        const void *hp = take(&k, sizeof h);
        const char *nm = take(&k, sizeof c->name);
        const uint8_t *ht = take(&k, 2 * MD_MAX_FAREND);
        if (!hp || !nm || !ht)
            return -1;
        memcpy(c->head, ht, MD_MAX_FAREND);
        memcpy(c->tail, ht + MD_MAX_FAREND, MD_MAX_FAREND);
        memcpy(h, hp, sizeof h);
        if (h[0] >= n_kinds || h[2] > h[1] || !h[2])
            return -1;
        c->kind = h[0];
        c->n = h[1];
        c->quiet = h[2];
        c->nv = h[3];
        memcpy(c->name, nm, sizeof c->name);
        c->name[sizeof c->name - 1] = '\0';
        c->rows = take(&k, (size_t)c->n * 8 * sizeof(int32_t));
        if (!c->rows)
            return -1;
        c->v = malloc((size_t)(c->nv ? c->nv : 1) * sizeof(md_vpres_msg));
        if (!c->v)
            return -1;
        c->qv = 0;
        for (uint32_t j = 0; j < c->nv; j++) {
            const uint8_t *e = take(&k, 24);
            if (!e)
                return -1;
            uint64_t t;
            int32_t rms[3];
            memcpy(&t, e, 8);
            memcpy(rms, e + 12, sizeof rms);
            c->v[j].t_ns = t;
            c->v[j].node = e[8];
            c->v[j].present = e[9];
            memcpy(c->v[j].rms_mv, rms, sizeof rms);
            if (t < (uint64_t)c->quiet * (1000000000u / MD_FS_HZ))
                c->qv = j + 1;
        }
    }
    return k.p == k.end ? 0 : -1;
}

/* xorshift64*: the stream's own random numbers, so a seed gives the same soak anywhere */
static uint64_t rng_s;
static double urand(void)
{
    rng_s ^= rng_s >> 12;
    rng_s ^= rng_s << 25;
    rng_s ^= rng_s >> 27;
    return (double)((rng_s * 2685821657736338717ull) >> 11) / 9007199254740992.0;
}

static long rss_kb(void)
{
    struct rusage u;
    getrusage(RUSAGE_SELF, &u);
    return u.ru_maxrss;
}

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

typedef struct {
    uint64_t sample, clip_sample;
    uint32_t clip;
    int in_quiet, near_seam;
    md_decision d;
} trip_rec;

/* A seam may bring far-end phases back (a section restored) but never take one
 * away: a far-end phase lost together with a step in the current is what a
 * break looks like, and no clip in the library is one. */
static bool may_follow(const uint8_t *state, const clip *c)
{
    for (unsigned i = 0; i < MD_MAX_FAREND; i++)
        if ((c->head[i] & state[i]) != state[i])
            return false;
    return true;
}

static uint32_t elig[MAX_CLIPS];

static md_feeder F;
static md_fe_track T;
static md_settings S;
static uint64_t gsample, total, next_seam_end, seams, restorations;
static uint32_t seen_events, n_events, n_trips, events_near_seam;
static trip_rec trips[MAX_TRIPS];
static float closest[MAX_KINDS];
static uint32_t verdicts[MAX_KINDS], clips_played[MAX_KINDS];
static uint64_t eng_ns, eng_max_ns_per_s, blk_ns;
static uint32_t blk_n;

/* Run rows [a, b) of clip c, its row a at stream sample gsample, with the
 * clip's far-end messages of that stretch moved onto the stream's clock. */
static void play(const clip *c, uint32_t ci, uint32_t a, uint32_t b, int quiet)
{
    const uint64_t step = 1000000000u / MD_FS_HZ, fresh_ns = (uint64_t)S.farend_fresh_us * 1000u;
    const int64_t v_base_ns = ((int64_t)gsample - (int64_t)a) * (int64_t)step;
    uint32_t vi = 0;
    uint64_t t_first = (uint64_t)a * step;
    while (vi < c->nv && c->v[vi].t_ns < t_first)
        vi++;
    for (uint32_t i = a; i < b && gsample < total; i++, gsample++) {
        uint64_t t_ns = gsample * step;
        uint64_t clip_t = (uint64_t)i * step;
        while (vi < c->nv && c->v[vi].t_ns <= clip_t) {
            const md_vpres_msg *m = &c->v[vi++];
            md_fe_track_msg(&T, m->node, m->present, m->rms_mv, (uint64_t)(v_base_ns + (int64_t)m->t_ns));
        }
        md_fe_track_tick(&T, t_ns, fresh_ns);
        int32_t x[MD_NCH];
        md_phase_channels(c->rows + (size_t)i * 8, x);
        uint64_t t0 = now_ns();
        bool tripped = md_feeder_sample(&F, x, T.fe.n_nodes ? &T.fe : NULL);
        uint64_t dt = now_ns() - t0;
        eng_ns += dt;
        blk_ns += dt;
        if (++blk_n == MD_FS_HZ) {          /* engine time per second of signal: the worst second */
            if (blk_ns > eng_max_ns_per_s)
                eng_max_ns_per_s = blk_ns;
            blk_ns = 0;
            blk_n = 0;
        }
        if (F.n_events != seen_events) {
            seen_events = F.n_events;
            n_events++;
            if (gsample < next_seam_end)
                events_near_seam++;
            if (!F.last_event.trip) {
                if (!verdicts[c->kind] || F.last_event.margin > closest[c->kind])
                    closest[c->kind] = F.last_event.margin;
                verdicts[c->kind]++;
            }
        }
        if (tripped) {
            if (n_trips < MAX_TRIPS)
                trips[n_trips] = (trip_rec){ gsample, i, ci, quiet, gsample < next_seam_end, F.trip };
            n_trips++;
            md_feeder_init(&F, &S);          /* the breaker is reclosed: the relay starts again */
            seen_events = 0;
        }
    }
}

int main(int argc, char **argv)
{
    if (argc != 6) {
        fprintf(stderr, "usage: soak LIBRARY SETTINGS HOURS SEED MEAN_GAP_S\n");
        return 2;
    }
    if (load(argv[1]) || !n_clips) {
        fprintf(stderr, "soak: bad library %s\n", argv[1]);
        return 1;
    }
    md_settings_default(&S);
    FILE *sf = fopen(argv[2], "r");
    if (!sf) {
        fprintf(stderr, "soak: no settings %s\n", argv[2]);
        return 1;
    }
    static char text[65536];
    size_t tn = fread(text, 1, sizeof text - 1, sf);
    fclose(sf);
    text[tn] = '\0';
    if (md_settings_parse(&S, text, 1) != 0) {
        fprintf(stderr, "soak: bad settings\n");
        return 1;
    }
    double hours = atof(argv[3]);
    rng_s = strtoull(argv[4], NULL, 10) * 0x9E3779B97F4A7C15ull + 1;
    double mean_gap = atof(argv[5]);
    total = (uint64_t)(hours * 3600.0 * MD_FS_HZ);
    md_feeder_init(&F, &S);
    md_fe_track_init(&T, fecfg.n_nodes, fecfg.phases, fecfg.v_thr);
    long rss0 = rss_kb();
    uint64_t wall0 = now_ns();
    uint8_t state[MD_MAX_FAREND];
    memcpy(state, start_mask, sizeof state);
    while (gsample < total) {
        uint32_t ne = 0;
        for (uint32_t i = 0; i < n_clips; i++)
            if (may_follow(state, &C[i]))
                elig[ne++] = i;
        if (!ne) {
            fprintf(stderr, "soak: no clip can follow far-end state %u %u %u %u\n", state[0], state[1], state[2],
                    state[3]);
            return 1;
        }
        uint32_t ci = elig[(uint32_t)(urand() * ne) % ne];
        const clip *c = &C[ci];
        if (memcmp(c->head, state, sizeof state) != 0)
            restorations++;
        memcpy(state, c->tail, sizeof state);
        /* a seam: the stream steps from the previous clip into this clip's quiet head */
        seams++;
        next_seam_end = gsample + SEAM_MS * (MD_FS_HZ / 1000u);
        double gap = -mean_gap * log(1.0 - urand());
        uint64_t want = (uint64_t)(gap * MD_FS_HZ);
        /* the quiet head is cut where it loops without a step (host/eval/soak.py), so
         * its tail, whole repeats of it and then the clip join without a seam */
        uint32_t r = (uint32_t)(want % c->quiet);
        if (r)
            play(c, ci, c->quiet - r, c->quiet, 1);
        for (uint64_t q = want / c->quiet; q > 0 && gsample < total; q--)
            play(c, ci, 0, c->quiet, 1);
        clips_played[c->kind]++;
        play(c, ci, 0, c->n, 0);
    }
    double wall_s = (double)(now_ns() - wall0) / 1e9;
    long rss1 = rss_kb();

    printf("{\"hours\":%.3f,\"samples\":%llu,\"seed\":%s,\"mean_gap_s\":%.1f,\"seams\":%llu,\"events\":%u,"
           "\"restorations\":%llu,\"events_near_seam\":%u,\"trips\":%u,\"wall_s\":%.1f,\"engine_ns_per_sample\":%.1f,"
           "\"engine_worst_ms_per_signal_second\":%.3f,\"rss_kb_before\":%ld,\"rss_kb_after\":%ld,\"clips\":{",
           hours, (unsigned long long)gsample, argv[4], mean_gap, (unsigned long long)seams, n_events,
           (unsigned long long)restorations, events_near_seam, n_trips, wall_s, gsample ? (double)eng_ns / (double)gsample : 0.0,
           (double)eng_max_ns_per_s / 1e6, rss0, rss1);
    for (uint32_t k = 0; k < n_kinds; k++) {
        printf("%s\"%s\":{\"played\":%u,\"no_trip_verdicts\":%u,\"closest_margin\":", k ? "," : "", kinds[k],
               clips_played[k], verdicts[k]);
        if (verdicts[k])
            printf("%.4f}", (double)closest[k]);
        else
            printf("null}");
    }
    printf("},\"trip_list\":[");
    for (uint32_t i = 0; i < n_trips && i < MAX_TRIPS; i++)
        printf("%s{\"sample\":%llu,\"clip\":\"%s\",\"kind\":\"%s\",\"clip_sample\":%llu,\"in_quiet\":%d,"
               "\"near_seam\":%d,\"cause\":\"%s\",\"phases\":%u,\"margin\":%.4f}",
               i ? "," : "", (unsigned long long)trips[i].sample, C[trips[i].clip].name, kinds[C[trips[i].clip].kind],
               (unsigned long long)trips[i].clip_sample, trips[i].in_quiet, trips[i].near_seam,
               md_cause_name(trips[i].d.cause), trips[i].d.phases, (double)trips[i].d.margin);
    printf("]}\n");
    return 0;
}
