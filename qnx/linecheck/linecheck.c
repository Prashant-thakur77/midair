/* linecheck: the pre-close test (PLAN 6.6), on request from lockoutd.
 *
 * lockoutd sends a pulse (MIDAIR_PULSE_LINECHECK, value = feeder) when two
 * crew members have asked to close a locked feeder. linecheck then:
 *   1. sets that feeder's bit in the GOOSE PROBE dataset (retransmitted): the
 *      station box closes the probe contact, which energises the line through
 *      a limiting resistor for 200 ms (in sim mode svpub answers from the
 *      feeder model),
 *   2. watches the feeder's far-end VPRES (samplerd's table) for the probe
 *      window: only messages received after the probe went out count,
 *   3. PASS when every configured far-end node reported every one of its
 *      phases present in one message (a phase that also reports an RMS must
 *      reach the node's presence threshold); FAIL otherwise, naming the
 *      missing phases and the first node that did not see them (the span
 *      hint for the crew ticket),
 *   4. clears the PROBE bit and sends the result to lockoutd over
 *      /dev/breaker/F<n> with the LINECHECK role.
 * No answer, no network, no far-end node configured, or the breaker IED says
 * the breaker is closed (the far end would answer from the live line): FAIL.
 * Unknown is never present. Priority 40 (PLAN 6.1). No heap after init. */
#include "linecheck.h"

#include <errno.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bkr.h"
#include "ethio.h"
#include "feconf.h"
#include "goose.h"
#include "ipc.h"
#include "rt.h"
#include "shm.h"
#include "tables.h"
#include "timeutil.h"

#define PROBE_NS 200000000ull       /* the station box energises for 200 ms */
#define WINDOW_NS 240000000ull      /* plus margin for the last VPRES to arrive */

typedef struct {
    bool active;
    uint64_t t0;
    uint64_t count[FECONF_MAX_NODES];   /* slot counters already looked at */
    lc_probe_view v;
} probe_t;

typedef struct {
    feconf conf;
    midair_vpres_table *vp;
    midair_bkr_table *bk;
    ethio eth;
    bool have_eth;
    goose_retx retx;
    uint8_t probe_bits;
    probe_t pr[MIDAIR_MAX_FEEDERS];
    bkr_conn *bkr[MIDAIR_MAX_FEEDERS];
    unsigned runs, passes, fails;
} lc_t;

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

/* Does one VPRES message show this phase present? A node that also reports
 * an RMS must reach its presence threshold on that phase. */
static uint8_t phases_ok(uint8_t present, const int32_t rms_mv[3], float vthr)
{
    uint8_t ok = 0;
    for (int p = 0; p < 3; p++) {
        if (!(present & (1u << p)))
            continue;
        if (rms_mv[p] != 0 && (float)rms_mv[p] / 1000.0f < vthr)
            continue;
        ok |= (uint8_t)(1u << p);
    }
    return ok;
}

void lc_observe(lc_probe_view *v, unsigned node, uint8_t want, uint8_t present, const int32_t rms_mv[3], float vthr)
{
    if (node >= LC_MAX_NODES)
        return;
    uint8_t ok = phases_ok(present, rms_mv, vthr) & want;
    v->seen[node] |= ok;
    if (ok == want)
        v->full[node] = true;
    v->msgs[node]++;
}

bool lc_verdict(const lc_probe_view *v, unsigned n_nodes, const uint8_t *want, uint8_t *missing, int32_t *span_hint)
{
    *missing = 0;
    *span_hint = -1;
    if (n_nodes == 0) {
        *missing = 7;   /* nothing to hear from: cannot prove the line whole */
        return false;
    }
    for (unsigned i = 0; i < n_nodes && i < LC_MAX_NODES; i++) {
        if (v->full[i])
            continue;
        *missing |= (uint8_t)(want[i] & ~v->seen[i]);
        if (*span_hint < 0)
            *span_hint = (int32_t)i;
    }
    if (*span_hint >= 0 && *missing == 0)
        *missing = 7;   /* every phase seen, but never all at once: treat as all missing */
    return *span_hint < 0;
}

static void send_probe(lc_t *C)
{
    goose_frame g;
    memset(&g, 0, sizeof g);
    goose_mac(0x03, g.hdr.dst);
    memcpy(g.hdr.src, C->eth.mac, 6);
    g.hdr.appid = GOOSE_APPID_PROBE;
    snprintf(g.gocbref, sizeof g.gocbref, "MIDAIRRelay/LLN0$GO$gcbProbe");
    snprintf(g.datset, sizeof g.datset, "MIDAIRRelay/LLN0$PROBE");
    snprintf(g.goid, sizeof g.goid, "PROBE");
    g.confrev = 1;
    goose_utc_from_ns(wall_ns(), g.t);
    ds_probe d = { C->probe_bits };
    ds_probe_put(&g, &d);
    goose_retx_sent(&C->retx, &g, mt_now_ns());
    uint8_t buf[1518];
    int n = goose_encode(&g, buf, sizeof buf);
    if (n > 0 && C->have_eth)
        (void)ethio_send(&C->eth, buf, (size_t)n);
}

static void finish(lc_t *C, int feeder, bool pass, uint8_t missing, int32_t span, const char *why)
{
    probe_t *p = &C->pr[feeder - 1];
    uint64_t now = mt_now_ns();
    if (C->probe_bits & (1u << (feeder - 1))) {
        C->probe_bits &= (uint8_t)~(1u << (feeder - 1));
        goose_retx_change(&C->retx, now);
        send_probe(C);
    }
    p->active = false;
    midair_linecheck_msg m = { (uint8_t)feeder, pass ? 1 : 0, missing, 0, span, wall_ns() };
    midair_reply r;
    memset(&r, 0, sizeof r);
    int rc = IPC_ERR_LINK;
    for (int attempt = 0; attempt < 2 && rc == IPC_ERR_LINK; attempt++) {
        if (!C->bkr[feeder - 1])
            C->bkr[feeder - 1] = bkr_open(feeder, MIDAIR_ROLE_LINECHECK);
        if (!C->bkr[feeder - 1])
            break;
        rc = bkr_cmd(C->bkr[feeder - 1], BKR_CMD_LINECHECK, &m, sizeof m, &r, sizeof r);
        if (rc == IPC_ERR_LINK) {
            bkr_close(C->bkr[feeder - 1]);
            C->bkr[feeder - 1] = NULL;
        }
    }
    C->runs++;
    if (pass)
        C->passes++;
    else
        C->fails++;
    printf("{\"ev\":\"linecheck\",\"feeder\":%d,\"result\":\"%s\",\"missing\":%u,\"span_hint\":%d,\"why\":\"%s\","
           "\"ms\":%.1f,\"msgs\":[",
           feeder, pass ? "pass" : "fail", missing, (int)span, why, (double)(now - p->t0) / 1e6);
    for (unsigned i = 0; i < C->conf.n_nodes[feeder - 1]; i++)
        printf("%s%u", i ? "," : "", p->v.msgs[i]);
    printf("],\"lockoutd\":%d}\n", rc);
    fflush(stdout);
}

/* A fresh breaker IED report says closed: the far end would answer from the
 * live line, not from the probe. */
static bool breaker_closed(const lc_t *C, int feeder, uint64_t now)
{
    if (!C->bk || C->bk->magic != MIDAIR_TABLE_MAGIC)
        return false;
    __typeof__(C->bk->b[0]) b;
    if (!mt_seq_read(&C->bk->b[feeder - 1].seq, &b, &C->bk->b[feeder - 1], sizeof b) || !b.valid)
        return false;
    bool fresh = !(now > b.rx_ns && now - b.rx_ns > 3000000000ull);
    return fresh && b.closed;
}

static void start(lc_t *C, int feeder)
{
    if (feeder < 1 || feeder > MIDAIR_MAX_FEEDERS) {
        printf("{\"ev\":\"linecheck_bad_request\",\"feeder\":%d}\n", feeder);
        fflush(stdout);
        return;
    }
    probe_t *p = &C->pr[feeder - 1];
    if (p->active)
        return;     /* already probing this feeder: one answer covers both requests */
    memset(p, 0, sizeof *p);
    p->t0 = mt_now_ns();
    unsigned n = C->conf.n_nodes[feeder - 1];
    if (n == 0) {
        finish(C, feeder, false, 7, -1, "no far-end node configured");
        return;
    }
    if (!C->have_eth || !C->vp) {
        finish(C, feeder, false, 7, -1, "no network: cannot probe");
        return;
    }
    if (breaker_closed(C, feeder, p->t0)) {
        finish(C, feeder, false, 7, -1, "breaker reported closed: the probe needs it open");
        return;
    }
    for (unsigned i = 0; i < n; i++) {
        const midair_vpres_slot *sl = &C->vp->slot[feeder - 1][i];
        midair_vpres_slot c;
        p->count[i] = mt_seq_read(&sl->seq, &c, sl, sizeof c) ? c.count : 0;
    }
    p->active = true;
    C->probe_bits |= (uint8_t)(1u << (feeder - 1));
    goose_retx_change(&C->retx, p->t0);
    send_probe(C);
    printf("{\"ev\":\"probe_start\",\"feeder\":%d,\"nodes\":%u}\n", feeder, n);
    fflush(stdout);
}

static void tick(lc_t *C, uint64_t now)
{
    if (goose_retx_due(&C->retx, now))
        send_probe(C);
    for (unsigned k = 0; k < MIDAIR_MAX_FEEDERS; k++) {
        probe_t *p = &C->pr[k];
        if (!p->active)
            continue;
        unsigned n = C->conf.n_nodes[k];
        for (unsigned i = 0; i < n; i++) {
            const midair_vpres_slot *sl = &C->vp->slot[k][i];
            midair_vpres_slot c;
            if (!mt_seq_read(&sl->seq, &c, sl, sizeof c) || !c.valid || c.count == p->count[i])
                continue;
            p->count[i] = c.count;
            if (c.rx_ns <= p->t0)
                continue;   /* from before the probe went out */
            lc_observe(&p->v, i, C->conf.phases[k][i], c.present, c.rms_mv, C->conf.vthr[k][i]);
        }
        uint8_t missing;
        int32_t span;
        bool pass = lc_verdict(&p->v, n, C->conf.phases[k], &missing, &span);
        if (pass)
            finish(C, (int)k + 1, true, 0, -1, "every node saw every phase");
        else if (now - p->t0 >= WINDOW_NS)
            finish(C, (int)k + 1, false, missing, span, "far end did not see the probe on every phase");
    }
}

static int selftest(void)
{
    int fails = 0;
    const int32_t z[3] = { 0, 0, 0 };
    uint8_t want[2] = { 7, 6 };
    uint8_t miss;
    int32_t span;
    lc_probe_view v;

    memset(&v, 0, sizeof v);
    fails += lc_verdict(&v, 2, want, &miss, &span) || miss != 7 || span != 0;      /* nothing heard */
    lc_observe(&v, 0, 7, 7, z, 100.0f);
    lc_observe(&v, 1, 6, 6, z, 100.0f);
    fails += !lc_verdict(&v, 2, want, &miss, &span) || miss != 0 || span != -1;    /* all present */

    memset(&v, 0, sizeof v);
    lc_observe(&v, 0, 7, 7, z, 100.0f);
    lc_observe(&v, 1, 6, 4, z, 100.0f);                                             /* node 1 lost phase B */
    fails += lc_verdict(&v, 2, want, &miss, &span) || miss != 2 || span != 1;

    memset(&v, 0, sizeof v);
    const int32_t low[3] = { 150000, 20000, 150000 };                               /* B reported at 20 V */
    lc_observe(&v, 0, 7, 7, low, 100.0f);
    fails += lc_verdict(&v, 1, want, &miss, &span) || miss != 2 || span != 0;

    memset(&v, 0, sizeof v);
    lc_observe(&v, 0, 7, 3, z, 100.0f);                                             /* A,B then C: never together */
    lc_observe(&v, 0, 7, 4, z, 100.0f);
    fails += lc_verdict(&v, 1, want, &miss, &span) || miss != 7 || span != 0;

    fails += lc_verdict(&v, 0, want, &miss, &span) || miss != 7;                    /* no node configured */
    printf("linecheck selftest: %s\n", fails ? "FAIL" : "pass");
    return fails ? 1 : 0;
}

int linecheck_main(int argc, char **argv)
{
    static lc_t C;
    memset(&C, 0, sizeof C);
    const char *conf = NULL, *ifname = NULL;
    double duration = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--selftest"))
            return selftest();
        if (!strcmp(argv[i], "--conf") && i + 1 < argc)
            conf = argv[++i];
        else if (!strcmp(argv[i], "--if") && i + 1 < argc)
            ifname = argv[++i];
        else if (!strcmp(argv[i], "--duration") && i + 1 < argc)
            duration = atof(argv[++i]);
        else {
            fprintf(stderr, "usage: linecheck --conf FILE --if IFACE [--duration S] | --selftest\n");
            return 2;
        }
    }
    if (!conf) {
        fprintf(stderr, "linecheck: --conf is required (the far-end nodes, same file as edged)\n");
        return 2;
    }
    int bad_line = 0, r = feconf_load(&C.conf, conf, &bad_line);
    if (r != 0) {
        if (r == -1)
            fprintf(stderr, "linecheck: %s: %s\n", conf, strerror(errno));
        else
            fprintf(stderr, "linecheck: %s: bad line %d\n", conf, bad_line);
        return 2;
    }
    if (ifname && ethio_open(&C.eth, ifname) == 0)
        C.have_eth = true;
    else
        fprintf(stderr, "linecheck: no network interface%s%s: every request will FAIL\n", ifname ? " " : "",
                ifname ? ifname : "");
    C.vp = midair_shm_map("vpres", sizeof(midair_vpres_table), 1);
    C.bk = midair_shm_map("bkr", sizeof(midair_bkr_table), 1);
    if (!C.vp)
        fprintf(stderr, "linecheck: VPRES table: %s: every request will FAIL\n", strerror(errno));
    ipc_server *srv = ipc_server_open("linecheck");
    if (!srv) {
        fprintf(stderr, "linecheck: cannot register: %s\n", strerror(errno));
        return 1;
    }
    goose_retx_init(&C.retx, 1000, mt_now_ns());
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    signal(SIGPIPE, SIG_IGN);
    rt_result rr = rt_setup(RT_PRIO_LINECHECK, RT_CORES_SERVICE);
    char d[96];
    fprintf(stderr, "linecheck: %u feeders, %s\n", C.conf.n_feeders, rt_describe(&rr, d, sizeof d));
    uint64_t t0 = mt_now_ns();
    while (!atomic_load(&g_stop)) {
        ipc_event ev;
        ipc_server_wait(srv, &ev, 1);
        if (ev.kind == IPC_EV_PULSE && ev.code == MIDAIR_PULSE_LINECHECK)
            start(&C, (int)ev.value);
        else if (ev.kind == IPC_EV_MSG)
            ipc_reply(srv, ev.rcvid, -1, NULL, 0);   /* linecheck takes pulses only */
        uint64_t now = mt_now_ns();
        tick(&C, now);
        if (duration > 0 && (double)(now - t0) / 1e9 >= duration)
            break;
    }
    for (int k = 1; k <= MIDAIR_MAX_FEEDERS; k++)
        if (C.pr[k - 1].active)
            finish(&C, k, false, 7, -1, "stopped during the probe");
    fprintf(stderr, "linecheck: %u runs, %u pass, %u fail\n", C.runs, C.passes, C.fails);
    for (int k = 0; k < MIDAIR_MAX_FEEDERS; k++)
        if (C.bkr[k])
            bkr_close(C.bkr[k]);
    ipc_server_close(srv);
    return 0;
}
