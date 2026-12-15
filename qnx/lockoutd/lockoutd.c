/* lockoutd: the one place that can move a breaker.
 *
 * Owns /dev/breaker/F1..F8 (QNX: a resource manager attached with
 * secpol_resmgr_attach on a channel created with _NTO_CHF_DISCONNECT; host:
 * the "lockoutd" IPC server). Persists lock state in a two-copy lock file
 * before acknowledging anything, publishes the GOOSE TRIP dataset with
 * retransmission, mirrors it on hardwired GPIO outputs, marks a feeder BLIND
 * the moment its feederd connection drops, and enforces the close rules in
 * lock_core.c. Priority 54 (ARCHITECTURE §1); the first MIDAIR process to start. */
#include "lockoutd.h"

#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "bkr.h"
#include "ethio.h"
#include "goose.h"
#include "gpio.h"
#include "ipc.h"
#include "lock_core.h"
#include "lockfile.h"
#include "mlog.h"
#include "rt.h"
#include "shm.h"
#include "tables.h"
#include "timeutil.h"

#define BKR_STALE_NS (3ull * 1000000000ull)

typedef struct {
    int used;
    int client;
    int role;
    int feeder;
    pid_t pid;
    uid_t uid;
} conn_t;

typedef struct {
    lk_core core;
    const char *lock_path;
    const char *status_path;
    ethio eth;
    int have_eth;
    const char *ifname;         /* GOOSE interface; opened again until it works (io-sock starts after us) */
    uint64_t eth_next_try_ns;
    goose_retx retx;
    goose_retx probe_retx;
    uint8_t probe_bits;
    midair_bkr_table *bk;
    int lc_coid;
    uint64_t lc_next_ns;
    uid_t role_uid[5];          /* required uid per role; (uid_t)-1 = any */
    uint64_t storage_errors, goose_sent, trips, refusals;
    uint64_t last_persist_us, max_persist_us;
    conn_t conn[IPC_MAX_CLIENTS * 2];
} lockoutd_t;

static atomic_int g_stop;

static void on_sig(int s)
{
    (void)s;
    atomic_store(&g_stop, 1);
}

void lockoutd_stop(void)
{
    atomic_store(&g_stop, 1);
}

static uint64_t wall_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static void logj(const char *ev, int feeder, const char *fmt, ...)
{
    char line[512];
    int n = snprintf(line, sizeof line, "{\"t\":%.6f,\"ev\":\"%s\",\"feeder\":%d", (double)mt_now_ns() / 1e9, ev,
                     feeder);
    if (fmt && *fmt && n > 0 && (size_t)n < sizeof line - 2) {
        va_list ap;
        va_start(ap, fmt);
        line[n++] = ',';
        int m = vsnprintf(line + n, sizeof line - (size_t)n - 1, fmt, ap);
        va_end(ap);
        if (m > 0)
            n += m < (int)(sizeof line - (size_t)n - 1) ? m : (int)(sizeof line - (size_t)n - 2);
    }
    if (n > (int)sizeof line - 2)
        n = (int)sizeof line - 2;
    line[n++] = '}';
    line[n] = '\0';
    puts(line);
    fflush(stdout);
    mlog_event(line);   /* every lock event also in slog2 on the target */
}

static void send_goose(lockoutd_t *L)
{
    goose_frame g;
    memset(&g, 0, sizeof g);
    goose_mac(0x01, g.hdr.dst);
    memcpy(g.hdr.src, L->eth.mac, 6);
    g.hdr.appid = GOOSE_APPID_TRIP;
    snprintf(g.gocbref, sizeof g.gocbref, "MIDAIRRelay/LLN0$GO$gcbTrip");
    snprintf(g.datset, sizeof g.datset, "MIDAIRRelay/LLN0$TRIP");
    snprintf(g.goid, sizeof g.goid, "TRIP");
    g.confrev = 1;
    goose_utc_from_ns(wall_ns(), g.t);
    ds_trip d;
    lk_goose_bits(&L->core, &d.trip, &d.close_permit);
    ds_trip_put(&g, &d);
    goose_retx_sent(&L->retx, &g, mt_now_ns());
    uint8_t buf[1518];
    int n = goose_encode(&g, buf, sizeof buf);
    if (n > 0 && L->have_eth && ethio_send(&L->eth, buf, (size_t)n) == 0)
        L->goose_sent++;
}

/* PROBE dataset: the probe-energise request bits, retransmitted like TRIP. */
static void send_probe(lockoutd_t *L)
{
    goose_frame g;
    memset(&g, 0, sizeof g);
    goose_mac(0x03, g.hdr.dst);
    memcpy(g.hdr.src, L->eth.mac, 6);
    g.hdr.appid = GOOSE_APPID_PROBE;
    snprintf(g.gocbref, sizeof g.gocbref, "MIDAIRRelay/LLN0$GO$gcbProbe");
    snprintf(g.datset, sizeof g.datset, "MIDAIRRelay/LLN0$PROBE");
    snprintf(g.goid, sizeof g.goid, "PROBE");
    g.confrev = 1;
    goose_utc_from_ns(wall_ns(), g.t);
    ds_probe d = { L->probe_bits };
    ds_probe_put(&g, &d);
    goose_retx_sent(&L->probe_retx, &g, mt_now_ns());
    uint8_t buf[1518];
    int n = goose_encode(&g, buf, sizeof buf);
    if (n > 0 && L->have_eth && ethio_send(&L->eth, buf, (size_t)n) == 0)
        L->goose_sent++;
}

static void update_probe(lockoutd_t *L, uint64_t now)
{
    uint8_t bits = lk_probe_bits(&L->core, now);
    if (bits != L->probe_bits) {
        for (unsigned k = 0; k < L->core.n_feeders; k++)
            if ((bits ^ L->probe_bits) & (1u << k))
                logj(bits & (1u << k) ? "probe_on" : "probe_off", (int)k + 1, "\"bits\":%u", bits);
        L->probe_bits = bits;
        goose_retx_change(&L->probe_retx, now);
        send_probe(L);
    } else if (goose_retx_due(&L->probe_retx, now)) {
        send_probe(L);
    }
}

static void set_gpio(lockoutd_t *L)
{
    for (unsigned k = 1; k <= L->core.n_feeders; k++)
        midair_gpio_set((int)k, L->core.f[k - 1].p.state != BKR_ST_CLOSED_OK);
}

static void ask_linecheck(lockoutd_t *L, int feeder)
{
    uint64_t now = mt_now_ns();
    if (L->lc_coid < 0 && now >= L->lc_next_ns) {
        L->lc_coid = ipc_connect("linecheck");
        L->lc_next_ns = now + 100000000ull;
    }
    if (L->lc_coid >= 0 && ipc_pulse(L->lc_coid, MIDAIR_PULSE_LINECHECK, feeder) != 0) {
        ipc_close(L->lc_coid);
        L->lc_coid = -1;
    }
    logj("linecheck_request", feeder, "\"linecheck_reachable\":%s", L->lc_coid >= 0 ? "true" : "false");
}

/* Carry out what the core asked for, in the order that keeps the lock safe:
 * persist first (fsync), then the breaker command, then the wire.
 *
 * When the lock file cannot be written: a change toward closing (closing =
 * true) stops here and returns false, and the caller puts the state back and
 * refuses (MIDAIR_REFUSE_STORAGE): nothing changed. Any other change (a trip, a
 * lock, a blind feeder) goes ahead, because the breaker must open whatever the
 * disk does, and the lock file is invalidated so the next boot locks every
 * feeder instead of believing an older copy. */
static bool apply_ex(lockoutd_t *L, unsigned act, int feeder, bool closing)
{
    if (act & LK_ACT_PERSIST) {
        uint64_t t0 = mt_now_ns();
        if (lockfile_write(L->lock_path, &L->core) != 0) {
            int e = errno;
            L->storage_errors++;
            if (closing) {
                logj("storage_error", feeder, "\"errno\":%d,\"refused\":true", e);
                return false;
            }
            int inv = lockfile_invalidate(L->lock_path);
            logj("storage_error", feeder, "\"errno\":%d,\"refused\":false,\"lock_file_invalidated\":%s", e,
                 inv == 0 ? "true" : "false");
        }
        L->last_persist_us = (mt_now_ns() - t0) / 1000u;
        if (L->last_persist_us > L->max_persist_us)
            L->max_persist_us = L->last_persist_us;
    }
    if (act & LK_ACT_GOOSE) {
        goose_retx_change(&L->retx, mt_now_ns());
        send_goose(L);
        set_gpio(L);
    }
    if (act & LK_ACT_PROBE)
        update_probe(L, mt_now_ns());
    if (act & LK_ACT_LINECHECK)
        ask_linecheck(L, feeder);
    if (act & LK_ACT_ALARM) {
        midair_bkr_status st;
        lk_status(&L->core, feeder, mt_now_ns(), &st);
        logj("alarm", feeder, "\"blind\":%s,\"state\":%u,\"cause\":%u", st.blind ? "true" : "false", st.state, st.cause);
    }
    return true;
}

static void apply(lockoutd_t *L, unsigned act, int feeder)
{
    (void)apply_ex(L, act, feeder, false);
}

/* After a crew or line-check command: a feeder that has just become CLOSED
 * must be on disk before anything moves. If it cannot be written, the state
 * before the command comes back and the command is refused. */
static lk_core g_before;

static int apply_cmd(lockoutd_t *L, unsigned act, int feeder, int rc)
{
    bool closing = L->core.f[feeder - 1].p.state == BKR_ST_CLOSED_OK &&
                   g_before.f[feeder - 1].p.state != BKR_ST_CLOSED_OK;
    if (!apply_ex(L, act, feeder, closing)) {
        L->core = g_before;
        return MIDAIR_REFUSE_STORAGE;
    }
    return rc;
}

#if !BKR_RESMGR            /* the QNX front-end keeps its connections in the OCBs */
static conn_t *conn_get(lockoutd_t *L, int client)
{
    for (unsigned i = 0; i < sizeof L->conn / sizeof L->conn[0]; i++)
        if (L->conn[i].used && L->conn[i].client == client)
            return &L->conn[i];
    return NULL;
}

static conn_t *conn_add(lockoutd_t *L, int client, pid_t pid, uid_t uid)
{
    conn_t *c = conn_get(L, client);
    if (c)
        return c;
    for (unsigned i = 0; i < sizeof L->conn / sizeof L->conn[0]; i++)
        if (!L->conn[i].used) {
            memset(&L->conn[i], 0, sizeof L->conn[i]);
            L->conn[i].used = 1;
            L->conn[i].client = client;
            L->conn[i].pid = pid;
            L->conn[i].uid = uid;
            return &L->conn[i];
        }
    return NULL;
}

static void conn_drop(lockoutd_t *L, int client)
{
    conn_t *c = conn_get(L, client);
    if (!c)
        return;
    if (c->role == MIDAIR_ROLE_FEEDER) {
        unsigned act = 0;
        lk_feederd_disconnected(&L->core, c->feeder, mt_now_ns(), wall_ns(), &act);
        logj("feederd_disconnected", c->feeder, "\"pid\":%d", (int)c->pid);
        apply(L, act, c->feeder);
    }
    c->used = 0;
}

#endif

/* One command. path_feeder: the /dev/breaker/Fn the command came in on. */
static int handle(lockoutd_t *L, conn_t *c, int path_feeder, int code, const uint8_t *body, unsigned len,
                  uint8_t *reply, unsigned *rlen)
{
    uint64_t now = mt_now_ns();
    unsigned act = 0;
    int rc;
    midair_reply rp;
    memset(&rp, 0, sizeof rp);
    *rlen = 0;
    switch (code) {
    case BKR_CMD_HELLO: {
        midair_hello_msg h;
        if (len < sizeof h)
            return MIDAIR_REFUSE_BAD;
        memcpy(&h, body, sizeof h);
        if (h.role < MIDAIR_ROLE_FEEDER || h.role > MIDAIR_ROLE_OBSERVER)
            return MIDAIR_REFUSE_BAD;
        if (L->role_uid[h.role] != (uid_t)-1 && c->uid != L->role_uid[h.role]) {
            L->refusals++;
            logj("refuse", path_feeder, "\"cmd\":\"hello\",\"role\":%u,\"uid\":%d,\"reason\":%d", h.role,
                 (int)c->uid, MIDAIR_REFUSE_ROLE);
            return MIDAIR_REFUSE_ROLE;
        }
        if (h.role == MIDAIR_ROLE_FEEDER && (h.feeder != path_feeder || h.feeder < 1 ||
                                            h.feeder > (int)L->core.n_feeders))
            return MIDAIR_REFUSE_FEEDER;
        if (c->role != MIDAIR_ROLE_NONE)  /* a connection speaks for one role, once */
            return c->role == h.role && c->feeder == path_feeder ? 0 : MIDAIR_REFUSE_ROLE;
        c->role = h.role;
        c->feeder = path_feeder;
        if (h.role == MIDAIR_ROLE_FEEDER) {
            lk_feederd_connected(&L->core, path_feeder, now, &act);
            logj("feederd_connected", path_feeder, "\"pid\":%d", (int)c->pid);
            apply(L, act, path_feeder);
        }
        return 0;
    }
    case BKR_CMD_TRIP: {
        midair_trip_msg m;
        if (len < sizeof m)
            return MIDAIR_REFUSE_BAD;
        memcpy(&m, body, sizeof m);
        if (c->role != MIDAIR_ROLE_FEEDER) {
            rc = MIDAIR_REFUSE_ROLE;
        } else if (m.feeder != c->feeder) {
            rc = MIDAIR_REFUSE_FEEDER;  /* a feederd may only trip its own feeder */
        } else {
            rc = lk_trip(&L->core, &m, wall_ns(), &act);
            if (rc == 0) {
                L->trips++;
                apply(L, act, m.feeder);
                logj("trip", m.feeder, "\"cause\":%u,\"phases\":%u,\"sample_decision\":%llu,\"persist_us\":%llu",
                     m.cause, m.phases, (unsigned long long)m.sample_decision,
                     (unsigned long long)L->last_persist_us);
            }
        }
        break;
    }
    case BKR_CMD_CLOSE_REQUEST: {
        midair_close_msg m;
        if (len < sizeof m)
            return MIDAIR_REFUSE_BAD;
        memcpy(&m, body, sizeof m);
        if (c->role != MIDAIR_ROLE_CREW)
            rc = MIDAIR_REFUSE_ROLE;
        else if (m.feeder != path_feeder)
            rc = MIDAIR_REFUSE_FEEDER;
        else {
            g_before = L->core;
            rc = lk_close_request(&L->core, m.feeder, m.crew_id, m.pin_hash, now, wall_ns(), &act);
            rc = apply_cmd(L, act, m.feeder, rc);
            logj(rc == 0 ? "close" : "close_refused", m.feeder, "\"crew\":%u,\"result\":%d", m.crew_id, rc);
        }
        break;
    }
    case BKR_CMD_LINECHECK: {
        midair_linecheck_msg m;
        if (len < sizeof m)
            return MIDAIR_REFUSE_BAD;
        memcpy(&m, body, sizeof m);
        if (c->role != MIDAIR_ROLE_LINECHECK)
            rc = MIDAIR_REFUSE_ROLE;
        else if (m.feeder != path_feeder)
            rc = MIDAIR_REFUSE_FEEDER;
        else {
            g_before = L->core;
            rc = lk_linecheck(&L->core, &m, now, wall_ns(), &act);
            rc = apply_cmd(L, act, m.feeder, rc);
            logj("linecheck_result", m.feeder, "\"pass\":%u,\"missing\":%u,\"result\":%d", m.pass, m.missing, rc);
        }
        break;
    }
    case BKR_CMD_PROBE: {
        midair_probe_msg m;
        if (len < sizeof m)
            return MIDAIR_REFUSE_BAD;
        memcpy(&m, body, sizeof m);
        if (c->role != MIDAIR_ROLE_LINECHECK)
            rc = MIDAIR_REFUSE_ROLE;
        else if (m.feeder != path_feeder)
            rc = MIDAIR_REFUSE_FEEDER;
        else {
            rc = lk_probe(&L->core, m.feeder, m.on != 0, now, &act);
            apply(L, act, m.feeder);
            logj(rc == 0 ? "probe" : "probe_refused", m.feeder, "\"on\":%u,\"result\":%d", m.on, rc);
        }
        break;
    }
    case BKR_CMD_STATUS: {
        midair_bkr_status st;
        lk_status(&L->core, path_feeder, now, &st);
        memcpy(reply, &st, sizeof st);
        *rlen = sizeof st;
        return 0;
    }
    default:
        return MIDAIR_REFUSE_BAD;
    }
    if (rc != 0) {
        L->refusals++;
        if (code == BKR_CMD_TRIP)
            logj("refuse", path_feeder, "\"cmd\":\"trip\",\"reason\":%d", rc);
    }
    rp.result = rc;
    rp.state = path_feeder >= 1 && path_feeder <= (int)L->core.n_feeders ? L->core.f[path_feeder - 1].p.state : 0;
    rp.ack_ns = mt_now_ns();
    memcpy(reply, &rp, sizeof rp);
    *rlen = sizeof rp;
    return rc;
}

static void tick(lockoutd_t *L)
{
    uint64_t now = mt_now_ns();
    if (!L->have_eth && L->ifname && now >= L->eth_next_try_ns) {
        L->eth_next_try_ns = now + 1000000000ull;
        if (ethio_open(&L->eth, L->ifname) == 0) {
            L->have_eth = 1;
            logj("goose_up", 0, "\"if\":\"%s\"", L->ifname);
            goose_retx_change(&L->retx, now);   /* say the lock state at once */
            send_goose(L);
        }
    }
    for (unsigned k = 1; k <= L->core.n_feeders; k++)
        midair_gpio_tick((int)k, L->core.f[k - 1].p.state != BKR_ST_CLOSED_OK, now);
    if (goose_retx_due(&L->retx, now))
        send_goose(L);
    update_probe(L, now);
    if (L->bk && L->bk->magic == MIDAIR_TABLE_MAGIC)
        for (unsigned k = 0; k < L->core.n_feeders; k++) {
            __typeof__(L->bk->b[0]) b;
            if (!mt_seq_read(&L->bk->b[k].seq, &b, &L->bk->b[k], sizeof b))
                continue;
            uint8_t healthy = b.healthy, valid = b.valid, closed = b.closed;
            uint64_t rx = b.rx_ns;
            uint64_t age = now > rx ? now - rx : 0;   /* samplerd may stamp after our clock read */
            bool ok = valid && healthy && age < BKR_STALE_NS;
            if (ok != L->core.breaker_healthy[k])
                logj("breaker_health", (int)k + 1, "\"healthy\":%s", ok ? "true" : "false");
            lk_breaker_health(&L->core, (int)k + 1, ok);
            lk_breaker_position(&L->core, (int)k + 1, ok && closed);
        }
}

static void write_status(lockoutd_t *L)
{
    if (!L->status_path)
        return;
    char tmp[512];
    snprintf(tmp, sizeof tmp, "%s.tmp", L->status_path);
    FILE *f = fopen(tmp, "w");
    if (!f)
        return;
    uint64_t now = mt_now_ns();
    fprintf(f, "{\"generation\":%llu,\"fire_season\":%s,\"goose_sent\":%llu,\"trips\":%llu,\"refusals\":%llu,"
               "\"storage_errors\":%llu,\"max_persist_us\":%llu,\"feeders\":[",
            (unsigned long long)L->core.generation, L->core.fire_season ? "true" : "false",
            (unsigned long long)L->goose_sent, (unsigned long long)L->trips, (unsigned long long)L->refusals,
            (unsigned long long)L->storage_errors, (unsigned long long)L->max_persist_us);
    for (unsigned k = 1; k <= L->core.n_feeders; k++) {
        midair_bkr_status st;
        lk_status(&L->core, (int)k, now, &st);
        fprintf(f, "%s{\"feeder\":%u,\"state\":%u,\"cause\":%u,\"blind\":%s,\"blind_ms\":%llu,\"trips\":%u,"
                   "\"closes\":%u,\"tokens\":%u,\"gpio\":%d}",
                k > 1 ? "," : "", k, st.state, st.cause, st.blind ? "true" : "false",
                (unsigned long long)st.blind_ms_total, st.trips, st.closes, st.tokens, midair_gpio_get((int)k));
    }
    fprintf(f, "]}\n");
    fclose(f);
    rename(tmp, L->status_path);
}

static int load_crew(lockoutd_t *L, const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    char line[128];
    while (fgets(line, sizeof line, f)) {
        unsigned id, pin;
        if (line[0] == '#' || sscanf(line, "%u %u", &id, &pin) != 2)
            continue;
        lk_add_crew(&L->core, id, pin);
    }
    fclose(f);
    return 0;
}

static int selftest(void)
{
    static lockoutd_t L;
    memset(&L, 0, sizeof L);
    char path[] = "/tmp/midair-lockoutd-selftest-XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0)
        return 1;
    close(fd);
    unlink(path);
    L.lock_path = path;
    L.lc_coid = -1;
    for (int r = 0; r < 5; r++)
        L.role_uid[r] = (uid_t)-1;
    lk_init(&L.core, 2, false, NULL, 0, wall_ns());
    conn_t c = { 1, 1, 0, 0, 0, 0 };
    uint8_t rep[IPC_MAX_MSG];
    unsigned rl;
    midair_hello_msg h = { MIDAIR_ROLE_FEEDER, 1, { 0, 0 } };
    int fails = 0;
    fails += handle(&L, &c, 1, BKR_CMD_HELLO, (uint8_t *)&h, sizeof h, rep, &rl) != 0;
    midair_trip_msg m;
    memset(&m, 0, sizeof m);
    m.feeder = 2;
    m.cause = 1;
    fails += handle(&L, &c, 1, BKR_CMD_TRIP, (uint8_t *)&m, sizeof m, rep, &rl) != MIDAIR_REFUSE_FEEDER;
    m.feeder = 1;
    fails += handle(&L, &c, 1, BKR_CMD_TRIP, (uint8_t *)&m, sizeof m, rep, &rl) != 0;
    lk_image img;
    fails += lockfile_read(path, &img) != 1 || img.f[0].state != BKR_ST_LOCKED;
    midair_close_msg cm = { 1, { 0, 0, 0 }, 1, 1 };
    fails += handle(&L, &c, 1, BKR_CMD_CLOSE_REQUEST, (uint8_t *)&cm, sizeof cm, rep, &rl) != MIDAIR_REFUSE_ROLE;
    unlink(path);

    /* the lock file cannot be written: a close is refused with the state put
     * back; a trip still goes ahead (the breaker must open) */
    static lockoutd_t B;
    memset(&B, 0, sizeof B);
    B.lock_path = "/nonexistent-midair-dir/lock.bin";
    B.lc_coid = -1;
    for (int r = 0; r < 5; r++)
        B.role_uid[r] = (uid_t)-1;
    lk_init(&B.core, 1, false, NULL, 0, wall_ns());
    fails += lk_add_crew(&B.core, 11, 1111) != 0 || lk_add_crew(&B.core, 22, 2222) != 0;
    lk_breaker_health(&B.core, 1, true);
    conn_t fc = { 1, 1, 0, 0, 0, 0 }, cc = { 1, 2, 0, 0, 0, 0 }, lc = { 1, 3, 0, 0, 0, 0 };
    midair_hello_msg hf = { MIDAIR_ROLE_FEEDER, 1, { 0, 0 } }, hc = { MIDAIR_ROLE_CREW, 1, { 0, 0 } },
                     hl = { MIDAIR_ROLE_LINECHECK, 1, { 0, 0 } };
    fails += handle(&B, &fc, 1, BKR_CMD_HELLO, (uint8_t *)&hf, sizeof hf, rep, &rl) != 0;
    fails += handle(&B, &cc, 1, BKR_CMD_HELLO, (uint8_t *)&hc, sizeof hc, rep, &rl) != 0;
    fails += handle(&B, &lc, 1, BKR_CMD_HELLO, (uint8_t *)&hl, sizeof hl, rep, &rl) != 0;
    midair_close_msg c1 = { 1, { 0, 0, 0 }, 11, 1111 }, c2 = { 1, { 0, 0, 0 }, 22, 2222 };
    fails += handle(&B, &cc, 1, BKR_CMD_CLOSE_REQUEST, (uint8_t *)&c1, sizeof c1, rep, &rl) != MIDAIR_REFUSE_TOKENS;
    /* two crew: waiting for the line check is not a close, it goes ahead */
    fails += handle(&B, &cc, 1, BKR_CMD_CLOSE_REQUEST, (uint8_t *)&c2, sizeof c2, rep, &rl) != MIDAIR_REFUSE_LINECHECK;
    fails += B.core.f[0].p.state != BKR_ST_CLOSE_PENDING_TEST;
    midair_linecheck_msg pass = { 1, 1, 0, 0, -1, 0 };
    uint64_t se = B.storage_errors;
    fails += handle(&B, &lc, 1, BKR_CMD_LINECHECK, (uint8_t *)&pass, sizeof pass, rep, &rl) != MIDAIR_REFUSE_STORAGE;
    uint8_t tb = 0, cp = 0;
    lk_goose_bits(&B.core, &tb, &cp);
    fails += B.core.f[0].p.state != BKR_ST_CLOSE_PENDING_TEST || cp != 0 || tb != 1u || B.storage_errors != se + 1;
    midair_trip_msg bt;
    memset(&bt, 0, sizeof bt);
    bt.feeder = 1;
    bt.cause = 1;
    fails += handle(&B, &fc, 1, BKR_CMD_TRIP, (uint8_t *)&bt, sizeof bt, rep, &rl) != 0;
    fails += B.core.f[0].p.state == BKR_ST_CLOSED_OK || B.core.f[0].p.state == BKR_ST_CLOSE_PENDING_TEST ||
             B.storage_errors != se + 2;
    printf("lockoutd selftest: %s\n", fails ? "FAIL" : "pass");
    return fails ? 1 : 0;
}

#if BKR_RESMGR
#include "lockoutd_qnx.inc"
#endif

int lockoutd_main(int argc, char **argv)
{
    mlog_init("lockoutd");
    static lockoutd_t L;
    memset(&L, 0, sizeof L);
    const char *ifname = NULL, *crew = NULL, *gpios = NULL;
    unsigned n_feeders = MIDAIR_MAX_FEEDERS;
    int fire = 0;
    double duration = 0;
#if defined(__QNX__)
    L.lock_path = "/data/midair/lock.bin";
#else
    static char lp[256];
    const char *run = getenv("MIDAIR_RUN");
    snprintf(lp, sizeof lp, "%s/lock.bin", run && *run ? run : "/tmp/midair-run");
    L.lock_path = lp;
#endif
    for (int r = 0; r < 5; r++)
        L.role_uid[r] = (uid_t)-1;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--selftest"))
            return selftest();
        if (!strcmp(argv[i], "--if") && i + 1 < argc)
            ifname = argv[++i];
        else if (!strcmp(argv[i], "--feeders") && i + 1 < argc)
            n_feeders = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--lock") && i + 1 < argc)
            L.lock_path = argv[++i];
        else if (!strcmp(argv[i], "--crew") && i + 1 < argc)
            crew = argv[++i];
        else if (!strcmp(argv[i], "--status") && i + 1 < argc)
            L.status_path = argv[++i];
        else if (!strcmp(argv[i], "--gpio") && i + 1 < argc)
            gpios = argv[++i];
        else if (!strcmp(argv[i], "--fire-season"))
            fire = 1;
        else if (!strcmp(argv[i], "--role-uid") && i + 1 < argc) {
            int role, uid;
            if (sscanf(argv[++i], "%d=%d", &role, &uid) != 2 || role < 1 || role > 4)
                return 2;
            L.role_uid[role] = (uid_t)uid;
        } else if (!strcmp(argv[i], "--duration") && i + 1 < argc)
            duration = atof(argv[++i]);
        else {
            fprintf(stderr, "usage: lockoutd [--if IFACE] [--feeders N] [--lock FILE] [--crew FILE] [--status FILE]\n"
                            "                [--gpio p1,p2,..] [--fire-season] [--role-uid ROLE=UID] | --selftest\n");
            return 2;
        }
    }
    if (n_feeders < 1 || n_feeders > MIDAIR_MAX_FEEDERS)
        return 2;
#if defined(__QNX__)
    if (gpios && !midair_gpio_hardware())
        mlog(MLOG_WARN, "built without the rpi_gpio client; --gpio drives no pin");
#endif
    /* 1. hold every hardwired trip line in TRIP before anything else */
    for (unsigned k = 1; k <= n_feeders; k++) {
#if defined(__QNX__)
        int pin = -1;               /* no hardwired output unless --gpio names one */
#else
        int pin = (int)k;           /* host: a file per feeder under $MIDAIR_RUN */
#endif
        if (gpios) {
            const char *p = gpios;
            for (unsigned j = 1; j < k && p; j++) {
                p = strchr(p, ',');
                if (p)
                    p++;
            }
            if (p)
                pin = atoi(p);
        }
        midair_gpio_setup((int)k, pin);
        midair_gpio_set((int)k, 1);
        midair_gpio_tick((int)k, 1, mt_now_ns());   /* TRIP pattern; until it runs the line is static,
                                                       which the station box also treats as unsafe */
    }
    /* 2. lock file: newest valid copy, or everything LOCKED */
    lk_image img;
    int r = lockfile_read(L.lock_path, &img);
    lk_init(&L.core, n_feeders, fire != 0, r == 1 ? img.f : NULL, r == 1 ? img.generation : 0, wall_ns());
    logj("boot", 0, "\"lock_file\":\"%s\",\"generation\":%llu", r == 1 ? "valid" : (r == 0 ? "none_or_invalid" : "io_error"),
         (unsigned long long)(r == 1 ? img.generation : 0));
    if (r != 1 && lockfile_write(L.lock_path, &L.core) != 0)
        logj("storage_error", 0, "\"errno\":%d", errno);
    /* a breaker IED we have not heard from is not healthy: no close until its BKR arrives */
    for (unsigned k = 1; k <= n_feeders; k++)
        lk_breaker_health(&L.core, (int)k, false);
    if (crew)
        load_crew(&L, crew);
    /* 3. the wire and the lines follow the lock state */
    L.lc_coid = -1;
    L.ifname = ifname;
    if (ifname && ethio_open(&L.eth, ifname) == 0)
        L.have_eth = 1;
    else if (ifname)
        mlog(MLOG_ERR, "cannot open %s for GOOSE yet (%s): retrying every second; the hardwired "
                        "trip line holds every feeder open meanwhile\n", ifname, strerror(errno));
    goose_retx_init(&L.retx, 1000, mt_now_ns());
    goose_retx_init(&L.probe_retx, 1000, mt_now_ns());
    send_goose(&L);
    set_gpio(&L);
    L.bk = midair_shm_map("bkr", sizeof(midair_bkr_table), 1);
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    signal(SIGPIPE, SIG_IGN);
    rt_result rr = rt_setup(RT_PRIO_LOCKOUTD, RT_CORES_PROTECTION);
    char d[96];
    mlog(MLOG_INFO, "%u feeders, fire season %s, %s", n_feeders, fire ? "on" : "off",
            rt_describe(&rr, d, sizeof d));
#if BKR_RESMGR
    return qnx_serve(&L, duration);
#else
    ipc_server *srv = ipc_server_open("lockoutd");
    if (!srv) {
        mlog(MLOG_ERR, "cannot open its channel");
        return 1;
    }
    uint64_t t0 = mt_now_ns(), next_status = t0;
    while (!atomic_load(&g_stop)) {
        ipc_event ev;
        ipc_server_wait(srv, &ev, 1);
        switch (ev.kind) {
        case IPC_EV_CONNECT:
            conn_add(&L, ev.client, ev.pid, ev.uid);
            break;
        case IPC_EV_DISCONNECT:
            conn_drop(&L, ev.client);
            break;
        case IPC_EV_MSG: {
#if defined(__QNX__)
            /* monolith: a channel opened by its own process sends no connect message, and only the process's
             * end disconnects it, so a hello is where a module's connection starts (again) */
            if (ev.code == BKR_CMD_HELLO) {
                conn_drop(&L, ev.client);
                conn_add(&L, ev.client, ev.pid, geteuid());
            }
#endif
            conn_t *c = conn_get(&L, ev.client);
            uint8_t rep[IPC_MAX_MSG];
            unsigned rl = 0;
            int st = MIDAIR_REFUSE_BAD;
            if (c && ev.len >= 4)
                st = handle(&L, c, ev.data[0], ev.code, ev.data + 4, ev.len - 4, rep, &rl);
            ipc_reply(srv, ev.rcvid, st, rep, rl);
            break;
        }
        default:
            break;
        }
        tick(&L);
        uint64_t now = mt_now_ns();
        if (now >= next_status) {
            write_status(&L);
            next_status = now + 50000000ull;
        }
        if (duration > 0 && (double)(now - t0) / 1e9 >= duration)
            break;
    }
    write_status(&L);
    ipc_server_close(srv);
    return 0;
#endif
}
