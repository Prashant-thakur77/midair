/* A small coverage-guided mutation fuzzer for GCC builds (no libFuzzer here).
 *
 * The codec sources are compiled with -fsanitize-coverage=trace-pc, so GCC
 * calls __sanitizer_cov_trace_pc() on every basic block. We hash consecutive
 * block addresses into an edge map (AFL style); an input that lights a new
 * edge joins the corpus. Mutations: bit flips, byte sets, interesting values,
 * inserts, deletes, truncation, splices and BER length tweaks.
 *
 * Usage: fuzz_<x> <seconds> <seed-dir> [rng-seed]
 * Prints executions, corpus size and edges; exits non-zero on a crash (ASan/abort). */
#include <dirent.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
void __sanitizer_cov_trace_pc(void);

#define MAP_SIZE (1u << 16)
#define MAX_CORPUS 4096
#define FUZZ_MAX_INPUT 1600

static uint8_t edge_map[MAP_SIZE];
static uint8_t virgin[MAP_SIZE];
static uintptr_t prev_loc;

__attribute__((no_sanitize_address, no_instrument_function))
void __sanitizer_cov_trace_pc(void)
{
    uintptr_t loc = (uintptr_t)__builtin_return_address(0);
    loc = (loc >> 4) ^ (loc << 8);
    edge_map[(loc ^ prev_loc) & (MAP_SIZE - 1)]++;
    prev_loc = loc >> 1;
}

typedef struct {
    uint8_t *data;
    size_t len;
} entry;

static entry corpus[MAX_CORPUS];
static size_t n_corpus;
static uint64_t rng_state;

static uint64_t rnd(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return rng_state;
}

static size_t count_new(void)
{
    size_t fresh = 0;
    for (size_t i = 0; i < MAP_SIZE; i++) {
        if (edge_map[i] && !virgin[i]) {
            virgin[i] = 1;
            fresh++;
        }
    }
    return fresh;
}

static const uint8_t *cur_data;
static size_t cur_len;
static const char *crash_path = "fuzz-crash.bin";

/* Save the input that crashed (abort, or ASan via its death callback). */
static void dump_crash(void)
{
    int fd = open(crash_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0 && cur_data) {
        ssize_t w = write(fd, cur_data, cur_len);
        (void)w;
        close(fd);
    }
}

static void on_abort(int sig)
{
    dump_crash();
    signal(sig, SIG_DFL);
    raise(sig);
}

void __asan_set_death_callback(void (*cb)(void));

static size_t run_one(const uint8_t *d, size_t n)
{
    cur_data = d;
    cur_len = n;
    memset(edge_map, 0, sizeof edge_map);
    prev_loc = 0;
    LLVMFuzzerTestOneInput(d, n);
    return count_new();
}

static void add(const uint8_t *d, size_t n)
{
    if (n_corpus >= MAX_CORPUS) {
        return;
    }
    corpus[n_corpus].data = malloc(n ? n : 1);
    memcpy(corpus[n_corpus].data, d, n);
    corpus[n_corpus].len = n;
    n_corpus++;
}

static size_t mutate(uint8_t *buf, size_t len)
{
    static const uint8_t interesting[] = { 0x00, 0x01, 0x7F, 0x80, 0x81, 0x82, 0x83, 0xFF, 0x30, 0x60, 0x61, 0x84, 0x87, 0xA2, 0xAB };
    int rounds = 1 + (int)(rnd() % 4);
    for (int r = 0; r < rounds; r++) {
        if (len == 0) {
            buf[0] = (uint8_t)rnd();
            len = 1;
        }
        size_t pos = rnd() % len;
        switch (rnd() % 9) {
        case 0: buf[pos] ^= (uint8_t)(1u << (rnd() % 8)); break;
        case 1: buf[pos] = (uint8_t)rnd(); break;
        case 2: buf[pos] = interesting[rnd() % sizeof interesting]; break;
        case 3: /* insert */
            if (len < FUZZ_MAX_INPUT) {
                memmove(buf + pos + 1, buf + pos, len - pos);
                buf[pos] = (uint8_t)rnd();
                len++;
            }
            break;
        case 4: /* delete */
            memmove(buf + pos, buf + pos + 1, len - pos - 1);
            len--;
            break;
        case 5: len = pos; break; /* truncate */
        case 6: { /* splice from another corpus entry */
            const entry *e = &corpus[rnd() % n_corpus];
            if (e->len) {
                size_t from = rnd() % e->len;
                size_t n = 1 + rnd() % (e->len - from);
                if (pos + n > FUZZ_MAX_INPUT) {
                    n = FUZZ_MAX_INPUT - pos;
                }
                memcpy(buf + pos, e->data + from, n);
                if (pos + n > len) {
                    len = pos + n;
                }
            }
            break;
        }
        case 7: buf[pos] = (uint8_t)(buf[pos] + 1 + (rnd() % 3) - 2); break;
        default: /* 16-bit length field tweak */
            if (pos + 1 < len) {
                uint16_t v = (uint16_t)((buf[pos] << 8) | buf[pos + 1]);
                v = (uint16_t)(v + (rnd() % 64) - 32);
                buf[pos] = (uint8_t)(v >> 8);
                buf[pos + 1] = (uint8_t)v;
            }
            break;
        }
    }
    return len;
}

static void load_seeds(const char *dir)
{
    DIR *d = opendir(dir);
    if (!d) {
        perror(dir);
        exit(2);
    }
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.') {
            continue;
        }
        char path[1024];
        snprintf(path, sizeof path, "%s/%s", dir, de->d_name);
        FILE *f = fopen(path, "rb");
        if (!f) {
            continue;
        }
        uint8_t buf[FUZZ_MAX_INPUT];
        size_t n = fread(buf, 1, sizeof buf, f);
        fclose(f);
        run_one(buf, n);
        add(buf, n);
    }
    closedir(d);
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s <seconds> <seed-dir> [rng-seed]\n", argv[0]);
        return 2;
    }
    double seconds = atof(argv[1]);
    rng_state = argc > 3 ? strtoull(argv[3], NULL, 0) : 0x9E3779B97F4A7C15ull;
    if (rng_state == 0) {
        rng_state = 1;
    }
    if (getenv("FUZZ_CRASH_FILE")) {
        crash_path = getenv("FUZZ_CRASH_FILE");
    }
    signal(SIGABRT, on_abort);
    signal(SIGSEGV, on_abort);
    __asan_set_death_callback(dump_crash);
    load_seeds(argv[2]);
    if (n_corpus == 0) {
        fprintf(stderr, "no seeds\n");
        return 2;
    }
    size_t edges = 0;
    for (size_t i = 0; i < MAP_SIZE; i++) {
        edges += virgin[i];
    }
    struct timespec t0, t;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    uint64_t execs = 0;
    uint8_t buf[FUZZ_MAX_INPUT + 1];
    double next_report = 60.0;
    for (;;) {
        const entry *e = &corpus[rnd() % n_corpus];
        memcpy(buf, e->data, e->len);
        size_t len = mutate(buf, e->len);
        size_t fresh = run_one(buf, len);
        execs++;
        if (fresh) {
            edges += fresh;
            add(buf, len);
        }
        if ((execs & 0x3FF) == 0) {
            clock_gettime(CLOCK_MONOTONIC, &t);
            double el = (double)(t.tv_sec - t0.tv_sec) + (double)(t.tv_nsec - t0.tv_nsec) / 1e9;
            if (el >= next_report) {
                printf("t=%.0fs execs=%llu corpus=%zu edges=%zu\n", el, (unsigned long long)execs, n_corpus, edges);
                fflush(stdout);
                next_report += 60.0;
            }
            if (el >= seconds) {
                printf("done: %.0f s, %llu executions, corpus %zu, edges %zu, crashes 0\n", el,
                       (unsigned long long)execs, n_corpus, edges);
                return 0;
            }
        }
    }
}
