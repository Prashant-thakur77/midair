/* lockoutd's QNX front-end, included by lockoutd.c (it uses that file's
 * static state and handle()). One resource manager owns /dev/breaker/F1..F8.
 *
 *  - channel: ChannelCreate(_NTO_CHF_DISCONNECT | _NTO_CHF_UNBLOCK) handed to
 *    dispatch_create_channel(), so the resource-manager layer gets the
 *    kernel's disconnect pulse when a client process dies and closes its
 *    OCBs: io_close_ocb() is where a dead feederd makes its feeder BLIND.
 *  - paths: secpol_resmgr_attach(), so owner, mode and ACL of each path come
 *    from the security policy when one is loaded.
 *  - one OCB per open(): a static pool (no heap after init) holding the
 *    connection's role, feeder and credentials.
 *  - commands: devctl() with __DIOTF(_DCMD_MISC, 0x40 + BKR_CMD_*, 512 bytes);
 *    the status goes back in ret_val, reply data in the devctl buffer.
 *  - a 1 ms timer pulse runs tick(): GOOSE retransmission and breaker health. */

struct lk_attr;
struct lk_ocb;
#define IOFUNC_ATTR_T struct lk_attr
#define IOFUNC_OCB_T struct lk_ocb
#include <sys/iofunc.h>     /* first: it picks up IOFUNC_ATTR_T / IOFUNC_OCB_T */
#include <sys/dispatch.h>
#include <devctl.h>
#include <secpol/secpol.h>
#include <sys/neutrino.h>

struct lk_attr {
    iofunc_attr_t hdr;
    int feeder;
};

struct lk_ocb {
    iofunc_ocb_t hdr;
    int used;
    conn_t conn;
};

#define LK_OCB_POOL 64
static struct lk_ocb g_ocb[LK_OCB_POOL];
static struct lk_attr g_attr[MIDAIR_MAX_FEEDERS];
static lockoutd_t *g_L;
static int g_next_client = 1;

static struct lk_ocb *ocb_calloc(resmgr_context_t *ctp, struct lk_attr *attr)
{
    (void)attr;
    for (int i = 0; i < LK_OCB_POOL; i++)
        if (!g_ocb[i].used) {
            struct lk_ocb *o = &g_ocb[i];
            memset(o, 0, sizeof *o);
            o->used = 1;
            o->conn.used = 1;
            o->conn.client = g_next_client++;
            struct _client_info info;
            if (ConnectClientInfo(ctp->info.scoid, &info, 0) == EOK) {
                o->conn.pid = info.pid;
                o->conn.uid = info.cred.euid;
            } else {
                o->conn.uid = (uid_t)-2;    /* unknown: matches no --role-uid */
            }
            return o;
        }
    errno = ENFILE;
    return NULL;
}

static void ocb_free(struct lk_ocb *o)
{
    o->used = 0;
}

static iofunc_funcs_t g_ocb_funcs = { .nfuncs = _IOFUNC_NFUNCS, .ocb_calloc = ocb_calloc, .ocb_free = ocb_free };
static iofunc_mount_t g_mount;

static int io_devctl(resmgr_context_t *ctp, io_devctl_t *msg, struct lk_ocb *ocb)
{
    int st = iofunc_devctl_default(ctp, msg, &ocb->hdr);
    if (st != _RESMGR_DEFAULT)
        return st;
    unsigned dcmd = (unsigned)msg->i.dcmd & 0xffffu;
    if ((dcmd >> 8) != _DCMD_MISC || (dcmd & 0xffu) < 0x40u)
        return ENOSYS;
    int code = (int)(dcmd & 0xffu) - 0x40;
    unsigned n = msg->i.nbytes;
    if (n > IPC_MAX_MSG)
        n = IPC_MAX_MSG;
    static uint8_t in[IPC_MAX_MSG];
    if (resmgr_msgget(ctp, in, n, sizeof msg->i) != (ssize_t)n)
        return EBADMSG;
    static uint8_t rep[IPC_MAX_MSG];
    unsigned rl = 0;
    int feeder = ocb->hdr.attr->feeder;
    int status = handle(g_L, &ocb->conn, feeder, code, in, n, rep, &rl);
    memset(&msg->o, 0, sizeof msg->o);
    msg->o.ret_val = status;
    msg->o.nbytes = rl;
    SETIOV(ctp->iov + 0, &msg->o, sizeof msg->o);
    SETIOV(ctp->iov + 1, rep, rl);
    return _RESMGR_NPARTS(rl ? 2 : 1);
}

static int io_close_ocb(resmgr_context_t *ctp, void *reserved, struct lk_ocb *ocb)
{
    if (ocb->conn.role == MIDAIR_ROLE_FEEDER) {
        unsigned act = 0;
        lk_feederd_disconnected(&g_L->core, ocb->conn.feeder, mt_now_ns(), wall_ns(), &act);
        logj("feederd_disconnected", ocb->conn.feeder, "\"pid\":%d", (int)ocb->conn.pid);
        apply(g_L, act, ocb->conn.feeder);
    }
    ocb->conn.used = 0;
    return iofunc_close_ocb_default(ctp, reserved, &ocb->hdr);
}

static int on_tick(message_context_t *ctp, int code, unsigned flags, void *handle_)
{
    (void)ctp;
    (void)code;
    (void)flags;
    (void)handle_;
    tick(g_L);
    return 0;
}

static int qnx_serve(lockoutd_t *L, double duration)
{
    g_L = L;
    int chid = ChannelCreate(_NTO_CHF_DISCONNECT | _NTO_CHF_UNBLOCK);
    if (chid == -1) {
        mlog(MLOG_ERR, "ChannelCreate: %s", strerror(errno));
        return 1;
    }
    dispatch_t *dpp = dispatch_create_channel(chid, DISPATCH_FLAG_NOLOCK);
    if (!dpp) {
        mlog(MLOG_ERR, "dispatch_create_channel: %s", strerror(errno));
        return 1;
    }
    resmgr_attr_t rattr;
    memset(&rattr, 0, sizeof rattr);
    rattr.nparts_max = 2;
    rattr.msg_max_size = sizeof(io_devctl_t) + IPC_MAX_MSG;
    static resmgr_connect_funcs_t cfuncs;
    static resmgr_io_funcs_t iofuncs;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &cfuncs, _RESMGR_IO_NFUNCS, &iofuncs);
    iofuncs.devctl = io_devctl;
    iofuncs.close_ocb = io_close_ocb;
    memset(&g_mount, 0, sizeof g_mount);
    g_mount.conf = IOFUNC_PC_ACL;       /* the policy may put ACLs on the path */
    g_mount.funcs = &g_ocb_funcs;
    for (unsigned k = 1; k <= L->core.n_feeders; k++) {
        struct lk_attr *a = &g_attr[k - 1];
        iofunc_attr_init(&a->hdr, S_IFCHR | 0660, NULL, NULL);
        a->hdr.mount = &g_mount;
        a->feeder = (int)k;
        char path[32];
        snprintf(path, sizeof path, "/dev/breaker/F%u", k);
        bool from_policy = false;
        if (secpol_resmgr_attach(NULL, dpp, &rattr, path, _FTYPE_ANY, 0, &cfuncs, &iofuncs, &a->hdr,
                                 &from_policy) == -1) {
            mlog(MLOG_ERR, "attach %s: %s", path, strerror(errno));
            return 1;
        }
        logj("attached", (int)k, "\"path\":\"%s\",\"from_policy\":%s", path, from_policy ? "true" : "false");
    }
    /* 1 ms tick as a timer pulse on our own channel */
    int code = pulse_attach(dpp, MSG_FLAG_ALLOC_PULSE, 0, on_tick, NULL);
    int self = message_connect(dpp, MSG_FLAG_SIDE_CHANNEL);
    if (code == -1 || self == -1) {
        mlog(MLOG_ERR, "tick set-up: %s", strerror(errno));
        return 1;
    }
    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, self, RT_PRIO_LOCKOUTD, code, 0);
    timer_t tid;
    if (timer_create(CLOCK_MONOTONIC, &ev, &tid) == -1) {
        mlog(MLOG_ERR, "timer_create: %s", strerror(errno));
        return 1;
    }
    struct itimerspec its = { { 0, 1000000 }, { 0, 1000000 } };
    timer_settime(tid, 0, &its, NULL);
    dispatch_context_t *ctp = dispatch_context_alloc(dpp);
    if (!ctp)
        return 1;
    uint64_t t0 = mt_now_ns(), next_status = t0;
    while (!atomic_load(&g_stop)) {
        dispatch_context_t *got = dispatch_block(ctp);
        if (!got) {
            if (errno == EINTR)
                continue;
            mlog(MLOG_ERR, "dispatch_block: %s", strerror(errno));
            return 1;
        }
        ctp = got;
        dispatch_handler(ctp);
        uint64_t now = mt_now_ns();
        if (now >= next_status) {
            write_status(L);
            next_status = now + 50000000ull;
        }
        if (duration > 0 && (double)(now - t0) / 1e9 >= duration)
            break;
    }
    write_status(L);
    return 0;
}
