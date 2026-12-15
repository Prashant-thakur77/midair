/* midair_mono: the monolith build. The same modules as the isolated build,
 * compiled from the same sources with the same settings, run as threads of
 * one process: one address space, one logger, one security type. Each module
 * thread sets its own SCHED_FIFO priority and run mask exactly as its process
 * does in the isolated build (rt_setup works per thread). It exists to measure
 * what process isolation buys (ARCHITECTURE §4); it is not the product.
 *
 *   midair_mono MODULE ARGS... [-- MODULE ARGS...]...
 *   midair_mono --selftest
 *
 * MODULE is lockoutd, samplerd, feederd, edged, linecheck, recorder, crewd or
 * labeller, with the arguments its own process takes. Modules start in the
 * order given; after lockoutd the monolith waits until it answers, as SLM's
 * dependencies make the isolated build wait. If any module returns or
 * crashes, the whole process ends and SLM restarts all of it: that is the
 * difference under test. SIGINT and SIGTERM end the process. */
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "bkr.h"
#include "crewd.h"
#include "dsp.h"
#include "edged.h"
#include "feederd.h"
#include "labeller.h"
#include "linecheck.h"
#include "lockoutd.h"
#include "mlog.h"
#include "recorder.h"
#include "samplerd.h"

#define MAX_MODULES 16
#define MAX_ARGS 48
#define STACK_BYTES (1u << 20)

typedef int (*module_main)(int, char **);

static const struct {
    const char *name;
    module_main fn;
} MODULES[] = {
    { "lockoutd", lockoutd_main }, { "samplerd", samplerd_main }, { "feederd", feederd_main },
    { "edged", edged_main },       { "linecheck", linecheck_main }, { "recorder", recorder_main },
    { "crewd", crewd_main },       { "labeller", labeller_main },
};
#define N_KINDS (sizeof MODULES / sizeof MODULES[0])

typedef struct {
    const char *name;
    module_main fn;
    int argc;
    char *argv[MAX_ARGS + 1];
    pthread_t th;
} instance;

static instance g_inst[MAX_MODULES];
static int g_n;

static module_main find(const char *name)
{
    for (unsigned k = 0; k < N_KINDS; k++)
        if (!strcmp(MODULES[k].name, name))
            return MODULES[k].fn;
    return NULL;
}

static void *run(void *arg)
{
    instance *m = arg;
    int rc = m->fn(m->argc, m->argv);
    /* a module ending ends the monolith: SLM restarts all of it */
    mlog(MLOG_ERR, "%s returned %d: the process ends", m->name, rc);
    exit(rc ? rc : 1);
}

static void sleep_ms(long ms)
{
    struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
}

/* Wait until lockoutd accepts a connection (an observer, which may only ask). */
static int wait_lockoutd(int ms)
{
    for (int t = 0; t < ms; t += 20) {
        bkr_conn *c = bkr_open(1, MIDAIR_ROLE_OBSERVER);
        if (c) {
            bkr_close(c);
            return 1;
        }
        sleep_ms(20);
    }
    return 0;
}

static int mono_parse(int argc, char **argv)
{
    g_n = 0;
    int i = 1;
    while (i < argc) {
        if (g_n == MAX_MODULES) {
            fprintf(stderr, "midair_mono: more than %d modules\n", MAX_MODULES);
            return -1;
        }
        instance *m = &g_inst[g_n];
        m->name = argv[i];
        m->fn = find(argv[i]);
        if (!m->fn) {
            fprintf(stderr, "midair_mono: unknown module '%s'\n", argv[i]);
            return -1;
        }
        m->argc = 0;
        m->argv[m->argc++] = argv[i++];
        while (i < argc && strcmp(argv[i], "--")) {
            if (m->argc == MAX_ARGS) {
                fprintf(stderr, "midair_mono: too many arguments for %s\n", m->name);
                return -1;
            }
            m->argv[m->argc++] = argv[i++];
        }
        m->argv[m->argc] = NULL;
        g_n++;
        if (i < argc)
            i++;               /* the "--" */
    }
    return g_n;
}

static int selftest(void)
{
    int fails = 0;
    for (unsigned k = 0; k < N_KINDS; k++) {
        char *av[] = { (char *)MODULES[k].name, "--selftest", NULL };
        int rc = MODULES[k].fn(2, av);
        printf("midair_mono: %s selftest %s\n", MODULES[k].name, rc ? "FAIL" : "pass");
        fails += rc != 0;
    }
    /* the argument parser: modules split on "--", unknown modules refused */
    char *ok[] = { "midair_mono", "lockoutd", "--feeders", "2", "--", "feederd", "--feeder", "1", "--",
                   "feederd", "--feeder", "2", NULL };
    char *bad[] = { "midair_mono", "lockoutd", "--", "shell", NULL };
    if (mono_parse(12, ok) != 3 || g_inst[0].argc != 3 || strcmp(g_inst[2].argv[2], "2") || g_inst[2].argv[3]) {
        printf("midair_mono: argument split FAIL\n");
        fails++;
    }
    if (mono_parse(4, bad) != -1) {
        printf("midair_mono: unknown module not refused\n");
        fails++;
    }
    printf("midair_mono selftest: %s\n", fails ? "FAIL" : "pass");
    return fails ? 1 : 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--selftest"))
        return selftest();
    if (mono_parse(argc, argv) <= 0) {
        fprintf(stderr, "usage: midair_mono MODULE ARGS... [-- MODULE ARGS...]... | --selftest\n");
        return 2;
    }
    mlog_fix_name("midair_mono");
    md_dft tmp;
    md_dft_init(&tmp);         /* build the shared DFT tables once, before any feeder thread */

    /* signals end the whole process: block them in every module thread and wait here */
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGINT);
    sigaddset(&set, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &set, NULL);
    signal(SIGPIPE, SIG_IGN);

    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, STACK_BYTES);
    for (int k = 0; k < g_n; k++) {
        instance *m = &g_inst[k];
        if (pthread_create(&m->th, &at, run, m)) {
            mlog(MLOG_ERR, "cannot start %s", m->name);
            return 1;
        }
        if (!strcmp(m->name, "lockoutd")) {
            if (!wait_lockoutd(5000)) {
                mlog(MLOG_ERR, "lockoutd did not answer within 5 s");
                return 1;
            }
        } else {
            sleep_ms(20);
        }
    }
    mlog(MLOG_INFO, "%d modules running in one process", g_n);
    int sig = 0;
    sigwait(&set, &sig);
    mlog(MLOG_INFO, "signal %d: the process ends", sig);
    fflush(NULL);
    _exit(0);
}
