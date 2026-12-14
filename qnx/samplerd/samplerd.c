/* samplerd: raw Ethernet in.
 *
 * Receives IEC 61850-9-2LE SV and GOOSE on one interface (QNX: /dev/bpf on
 * io-sock with a filter for 0x88BA/0x88B8, tagged or not; host: an AF_PACKET
 * socket), writes each feeder's samples into its shared-memory ring, checks
 * smpCnt continuity (lost samples per feeder), pulses that feeder's feederd
 * once per receive batch, and keeps the far-end VPRES and breaker BKR tables.
 * No heap after start-up. Priority 52 (PLAN 6.1). */
#include "samplerd.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "goose.h"
#include "ipc.h"
#include "msgs.h"
#include "ring.h"
#include "rt.h"
#include "shm.h"
#include "sv.h"
#include "tables.h"
#include "timeutil.h"

#if defined(__QNX__)
#include <net/bpf.h>
#include <net/if.h>
#include <sys/ioctl.h>
#else
#include <arpa/inet.h>
#include <linux/if_packet.h>
#include <net/ethernet.h>
#include <net/if.h>
#include <poll.h>
#include <sys/socket.h>
#endif

#define RX_BUF (1u << 20)

typedef struct {
    int fd;
#if defined(__QNX__)
    unsigned blen;
#endif
    uint8_t *buf;
} rx_t;

typedef struct {
    midair_ring *ring[MIDAIR_MAX_FEEDERS];
    int have_last[MIDAIR_MAX_FEEDERS];
    uint16_t last_smp[MIDAIR_MAX_FEEDERS];
    uint64_t frames[MIDAIR_MAX_FEEDERS], lost[MIDAIR_MAX_FEEDERS], rejected, other, goose;
    int coid[MIDAIR_MAX_FEEDERS];
    uint64_t next_connect_ns[MIDAIR_MAX_FEEDERS];
    int lock_coid;
    uint64_t lock_next_ns;
    midair_vpres_table *vp;
    midair_bkr_table *bk;
    unsigned n_feeders;
    uint8_t touched;
} sd_t;

static atomic_int stop_flag;

static void on_sig(int s)
{
    (void)s;
    atomic_store(&stop_flag, 1);
}

void samplerd_stop(void)
{
    atomic_store(&stop_flag, 1);
}

/* ---------------- input ---------------- */

#if defined(__QNX__)
static int rx_open(rx_t *r, const char *ifname)
{
    struct ifreq ifr;
    unsigned v = RX_BUF;
    r->fd = open("/dev/bpf", O_RDWR);
    if (r->fd < 0)
        return -1;
    ioctl(r->fd, BIOCSBLEN, &v);
    memset(&ifr, 0, sizeof ifr);
    snprintf(ifr.ifr_name, sizeof ifr.ifr_name, "%s", ifname);
    if (ioctl(r->fd, BIOCSETIF, &ifr) < 0)
        return -1;
    v = 1;
    if (ioctl(r->fd, BIOCIMMEDIATE, &v) < 0)
        return -1;
    /* accept 0x88BA or 0x88B8, untagged or behind one 802.1Q tag */
    struct bpf_insn insns[] = {
        BPF_STMT(BPF_LD + BPF_H + BPF_ABS, 12),
        BPF_JUMP(BPF_JMP + BPF_JEQ + BPF_K, 0x8100, 0, 1),
        BPF_STMT(BPF_LD + BPF_H + BPF_ABS, 16),
        BPF_JUMP(BPF_JMP + BPF_JEQ + BPF_K, SV_ETHERTYPE, 1, 0),
        BPF_JUMP(BPF_JMP + BPF_JEQ + BPF_K, GOOSE_ETHERTYPE, 0, 1),
        BPF_STMT(BPF_RET + BPF_K, 1518),
        BPF_STMT(BPF_RET + BPF_K, 0),
    };
    struct bpf_program prog = { sizeof insns / sizeof insns[0], insns };
    if (ioctl(r->fd, BIOCSETF, &prog) < 0)
        return -1;
    struct timeval tv = { 0, 5000 };
    ioctl(r->fd, BIOCSRTIMEOUT, &tv);
    if (ioctl(r->fd, BIOCGBLEN, &r->blen) < 0)
        return -1;
    r->buf = malloc(r->blen);
    return r->buf ? 0 : -1;
}
#else
static int rx_open(rx_t *r, const char *ifname)
{
    r->fd = socket(AF_PACKET, SOCK_RAW | SOCK_NONBLOCK, htons(ETH_P_ALL));
    if (r->fd < 0)
        return -1;
    struct sockaddr_ll a;
    memset(&a, 0, sizeof a);
    a.sll_family = AF_PACKET;
    a.sll_protocol = htons(ETH_P_ALL);
    a.sll_ifindex = (int)if_nametoindex(ifname);
    if (a.sll_ifindex == 0 || bind(r->fd, (struct sockaddr *)&a, sizeof a) != 0)
        return -1;
    int sz = 4 << 20;
    setsockopt(r->fd, SOL_SOCKET, SO_RCVBUF, &sz, sizeof sz);
    r->buf = malloc(2048);
    return r->buf ? 0 : -1;
}
#endif

/* ---------------- frames ---------------- */

static void notify_feeder(sd_t *sd, unsigned k)
{
    uint64_t now = mt_now_ns();
    if (sd->coid[k] < 0 && now >= sd->next_connect_ns[k]) {
        char nm[32];
        snprintf(nm, sizeof nm, "feeder%u", k + 1);
        sd->coid[k] = ipc_connect(nm);
        sd->next_connect_ns[k] = now + 100000000ull;   /* retry every 100 ms while feederd is away */
    }
    if (sd->coid[k] >= 0 && ipc_pulse(sd->coid[k], MIDAIR_PULSE_SAMPLES, 0) != 0 && errno != EAGAIN) {
        ipc_close(sd->coid[k]);
        sd->coid[k] = -1;
    }
}

static void on_goose(sd_t *sd, const uint8_t *f, size_t len)
{
    goose_frame g;
    if (goose_decode(f, len, &g) != GOOSE_OK) {
        sd->rejected++;
        return;
    }
    sd->goose++;
    uint64_t now = mt_now_ns();
    if (g.hdr.appid >= 0x1000u && g.hdr.appid < 0x1000u + 0x100u) {
        unsigned feeder = (g.hdr.appid - 0x1000u) >> 4, node = g.hdr.appid & 0xFu;
        ds_vpres v;
        if (feeder < 1 || feeder > sd->n_feeders || node >= MD_MAX_FAREND || ds_vpres_get(&g, &v) != GOOSE_OK)
            return;
        midair_vpres_slot *s = &sd->vp->slot[feeder - 1][node];
        mt_seq_begin(&s->seq);
        s->present = v.present;
        s->valid = 1;
        memcpy(s->rms_mv, v.rms_mv, sizeof s->rms_mv);
        s->stnum = g.stnum;
        s->sqnum = g.sqnum;
        s->rx_ns = now;
        s->count++;
        mt_seq_end(&s->seq);
    } else if (g.hdr.appid == GOOSE_APPID_BKR) {
        ds_bkr b;
        if (ds_bkr_get(&g, &b) != GOOSE_OK)
            return;
        bool changed = false;
        for (unsigned k = 0; k < sd->n_feeders; k++) {
            uint8_t closed = (uint8_t)((b.closed >> k) & 1u);
            changed |= !sd->bk->b[k].valid || sd->bk->b[k].closed != closed;
            mt_seq_begin(&sd->bk->b[k].seq);
            sd->bk->b[k].closed = closed;
            sd->bk->b[k].healthy = b.healthy;
            sd->bk->b[k].valid = 1;
            sd->bk->b[k].stnum = g.stnum;
            sd->bk->b[k].rx_ns = now;
            mt_seq_end(&sd->bk->b[k].seq);
        }
        if (changed) {
            if (sd->lock_coid < 0 && now >= sd->lock_next_ns) {
                sd->lock_coid = ipc_connect("lockoutd-events");
                sd->lock_next_ns = now + 100000000ull;
            }
            if (sd->lock_coid >= 0 && ipc_pulse(sd->lock_coid, MIDAIR_PULSE_BKR, 0) != 0 && errno != EAGAIN) {
                ipc_close(sd->lock_coid);
                sd->lock_coid = -1;
            }
        }
    }
}

static void on_frame(sd_t *sd, const uint8_t *f, size_t len, uint64_t rx)
{
    if (len < 14)
        return;
    size_t off = 12;
    uint16_t et = (uint16_t)(f[off] << 8 | f[off + 1]);
    if (et == 0x8100 && len >= 18) {
        off = 16;
        et = (uint16_t)(f[off] << 8 | f[off + 1]);
    }
    if (et == GOOSE_ETHERTYPE) {
        on_goose(sd, f, len);
        return;
    }
    if (et != SV_ETHERTYPE) {
        sd->other++;
        return;
    }
    uint16_t appid, smp;
    int32_t val[SV_NVALUES];
    uint32_t q[SV_NVALUES];
    if (sv_decode_92le_fast(f, len, &appid, &smp, val, q) != SV_OK || smp >= 4000) {
        sd->rejected++;
        return;
    }
    if (appid <= SV_APPID_BASE || appid > SV_APPID_BASE + sd->n_feeders) {
        sd->other++;
        return;
    }
    unsigned k = appid - SV_APPID_BASE - 1u;
    midair_sample s;
    memset(&s, 0, sizeof s);
    s.smpcnt = smp;
    s.rx_cycles = rx;
    memcpy(s.v, val, sizeof s.v);
    for (int c = 0; c < SV_NVALUES; c++)
        if (q[c] & SV_Q_TEST)
            s.flags |= MIDAIR_SF_TEST;
    if (sd->have_last[k]) {
        uint16_t want = (uint16_t)((sd->last_smp[k] + 1u) % 4000u);
        uint32_t gap = (uint32_t)((smp + 4000u - want) % 4000u);
        if (gap > 2000u)
            gap = 0;                /* a repeat or reorder, not a gap: keep it, count nothing */
        s.gap = gap;
        sd->lost[k] += gap;
        if (gap)
            atomic_fetch_add_explicit(&sd->ring[k]->lost, gap, memory_order_relaxed);
    }
    sd->have_last[k] = 1;
    sd->last_smp[k] = smp;
    sd->frames[k]++;
    atomic_fetch_add_explicit(&sd->ring[k]->frames, 1, memory_order_relaxed);
    midair_ring_put(sd->ring[k], &s);
    sd->touched |= (uint8_t)(1u << k);
}

static void flush_pulses(sd_t *sd)
{
    for (unsigned k = 0; k < sd->n_feeders; k++)
        if (sd->touched >> k & 1u)
            notify_feeder(sd, k);
    sd->touched = 0;
}

static void write_stats(const sd_t *sd, const char *path, double seconds)
{
    if (!path)
        return;
    char tmp[512];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f)
        return;
    fprintf(f, "{\"seconds\":%.3f,\"feeders\":%u,\"rejected\":%llu,\"goose\":%llu,\"other\":%llu,\"per_feeder\":[",
            seconds, sd->n_feeders, (unsigned long long)sd->rejected, (unsigned long long)sd->goose,
            (unsigned long long)sd->other);
    for (unsigned k = 0; k < sd->n_feeders; k++)
        fprintf(f, "%s{\"feeder\":%u,\"frames\":%llu,\"lost\":%llu}", k ? "," : "", k + 1,
                (unsigned long long)sd->frames[k], (unsigned long long)sd->lost[k]);
    fprintf(f, "]}\n");
    fclose(f);
    rename(tmp, path);
}

static int selftest(void)
{
    /* build a frame for feeder 2, run it through the same path into a private ring */
    static midair_ring r;
    static midair_vpres_table vp;
    static midair_bkr_table bk;
    sd_t sd;
    memset(&sd, 0, sizeof sd);
    midair_ring_init(&r, 2);
    sd.n_feeders = 2;
    sd.ring[1] = &r;
    sd.ring[0] = &r;
    sd.vp = &vp;
    sd.bk = &bk;
    sd.lock_coid = -1;
    sd.coid[0] = sd.coid[1] = -1;
    sd.next_connect_ns[0] = sd.next_connect_ns[1] = UINT64_MAX;
    sd.lock_next_ns = UINT64_MAX;
    sv_frame fr;
    memset(&fr, 0, sizeof fr);
    sv_feeder_mac(2, fr.hdr.dst);
    fr.hdr.appid = SV_APPID_BASE + 2;
    fr.n_asdu = 1;
    snprintf(fr.asdu[0].svid, sizeof fr.asdu[0].svid, "MIDAIRF2");
    fr.asdu[0].confrev = 1;
    int32_t v[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    uint32_t q[8] = { 0 };
    uint8_t buf[SV_FRAME_MAX];
    int fails = 0;
    for (int i = 0; i < 10; i++) {
        fr.asdu[0].smpcnt = (uint16_t)(i == 9 ? 12 : i);   /* last one jumps: 3 lost */
        sv_pack_92le(&fr.asdu[0], v, q);
        int n = sv_encode(&fr, buf, sizeof buf);
        if (n < 0)
            return 1;
        on_frame(&sd, buf, (size_t)n, (uint64_t)i);
    }
    fails += atomic_load(&r.head) != 10;
    fails += sd.lost[1] != 3;
    fails += r.s[9].gap != 3 || r.s[9].v[7] != 8;
    printf("samplerd selftest: %s (frames %llu, lost %llu)\n", fails ? "FAIL" : "pass",
           (unsigned long long)sd.frames[1], (unsigned long long)sd.lost[1]);
    return fails ? 1 : 0;
}

int samplerd_main(int argc, char **argv)
{
    const char *ifname = NULL, *stats = NULL;
    unsigned n_feeders = MIDAIR_MAX_FEEDERS;
    double duration = 0.0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--selftest"))
            return selftest();
        if (!strcmp(argv[i], "--if") && i + 1 < argc)
            ifname = argv[++i];
        else if (!strcmp(argv[i], "--feeders") && i + 1 < argc)
            n_feeders = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--stats") && i + 1 < argc)
            stats = argv[++i];
        else if (!strcmp(argv[i], "--duration") && i + 1 < argc)
            duration = atof(argv[++i]);
        else {
            fprintf(stderr, "usage: samplerd --if IFACE [--feeders N] [--stats FILE] [--duration S] | --selftest\n");
            return 2;
        }
    }
    if (!ifname || n_feeders < 1 || n_feeders > MIDAIR_MAX_FEEDERS) {
        fprintf(stderr, "samplerd: --if is required, --feeders 1..8\n");
        return 2;
    }
    static sd_t sd;
    memset(&sd, 0, sizeof sd);
    sd.n_feeders = n_feeders;
    sd.lock_coid = -1;
    for (unsigned k = 0; k < n_feeders; k++) {
        char nm[32];
        snprintf(nm, sizeof nm, "ring_F%u", k + 1);
        sd.ring[k] = midair_shm_map(nm, sizeof(midair_ring), 1);
        if (!sd.ring[k]) {
            perror("samplerd: ring");
            return 1;
        }
        uint64_t gen = midair_ring_valid(sd.ring[k]) ? atomic_load(&sd.ring[k]->writer_gen) : 0;
        if (!midair_ring_valid(sd.ring[k]))
            midair_ring_init(sd.ring[k], k + 1);
        atomic_store(&sd.ring[k]->writer_gen, gen + 1);  /* readers resync on a new writer */
        sd.coid[k] = -1;
    }
    sd.vp = midair_shm_map("vpres", sizeof(midair_vpres_table), 1);
    sd.bk = midair_shm_map("bkr", sizeof(midair_bkr_table), 1);
    if (!sd.vp || !sd.bk) {
        perror("samplerd: tables");
        return 1;
    }
    sd.vp->magic = MIDAIR_TABLE_MAGIC;
    sd.bk->magic = MIDAIR_TABLE_MAGIC;
    rx_t rx;
    memset(&rx, 0, sizeof rx);
    if (rx_open(&rx, ifname) != 0) {
        fprintf(stderr, "samplerd: cannot open %s: %s\n", ifname, strerror(errno));
        return 1;
    }
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    signal(SIGPIPE, SIG_IGN);
    rt_result rr = rt_setup(RT_PRIO_SAMPLERD, RT_CORES_PROTECTION);
    char d[96];
    fprintf(stderr, "samplerd: %s, %u feeders, %s\n", ifname, n_feeders, rt_describe(&rr, d, sizeof d));

    uint64_t t0 = mt_now_ns(), next_stats = t0 + 1000000000ull;
    while (!atomic_load(&stop_flag)) {
        uint64_t now = mt_now_ns();
#if defined(__QNX__)
        ssize_t n = read(rx.fd, rx.buf, rx.blen);
        if (n < 0 && errno != EINTR && errno != EAGAIN)
            break;
        for (uint8_t *p = rx.buf; n > 0 && p < rx.buf + n;) {
            const struct bpf_hdr *h = (const struct bpf_hdr *)p;
            on_frame(&sd, p + h->bh_hdrlen, h->bh_caplen, mt_cycles());
            p += BPF_WORDALIGN(h->bh_hdrlen + h->bh_caplen);
        }
#else
        struct pollfd pf = { rx.fd, POLLIN, 0 };
        if (poll(&pf, 1, 5) > 0) {
            for (int burst = 0; burst < 256; burst++) {
                struct sockaddr_ll from;
                socklen_t fl = sizeof from;
                ssize_t n = recvfrom(rx.fd, rx.buf, 2048, 0, (struct sockaddr *)&from, &fl);
                if (n <= 0)
                    break;
                if (from.sll_pkttype == PACKET_OUTGOING)
                    continue;
                on_frame(&sd, rx.buf, (size_t)n, mt_now_ns());
            }
        }
#endif
        flush_pulses(&sd);
        now = mt_now_ns();
        if (now >= next_stats) {
            write_stats(&sd, stats, (double)(now - t0) / 1e9);
            next_stats = now + 1000000000ull;
        }
        if (duration > 0 && (double)(now - t0) / 1e9 >= duration)
            break;
    }
    write_stats(&sd, stats, (double)(mt_now_ns() - t0) / 1e9);
    fprintf(stderr, "samplerd: stopped\n");
    return 0;
}
