/* Send IEC 61850 frames built with MIDAIR's own codecs.
 *
 *   inject <iface> sv <count> [appid] [svid]         9-2LE SV frames, 250 us apart
 *   inject <iface> trip <bits> [appid] [gocbref]     one GOOSE TRIP dataset frame
 *   inject <iface> vpres <feeder> <node> <present>   one GOOSE VPRES frame
 *   inject <iface> bkr <closed-bits>                 one GOOSE BKR frame
 *   inject <iface> flood <frames-per-s> <seconds>    junk GOOSE-ethertype frames (fault campaign)
 *
 * Optional environment: INJECT_DST=01:0c:cd:01:00:01 overrides the destination MAC. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "goose.h"
#include "rawsock.h"
#include "sv.h"
#include "timeutil.h"

static uint64_t now_unix_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static void dst_override(uint8_t mac[6])
{
    const char *e = getenv("INJECT_DST");
    unsigned m[6];
    if (e && sscanf(e, "%x:%x:%x:%x:%x:%x", &m[0], &m[1], &m[2], &m[3], &m[4], &m[5]) == 6) {
        for (int i = 0; i < 6; i++) {
            mac[i] = (uint8_t)m[i];
        }
    }
}

static void goose_base(goose_frame *g, const rawsock *s, uint16_t appid, const char *gocbref, const char *datset,
                       const char *goid)
{
    memset(g, 0, sizeof *g);
    goose_mac(1, g->hdr.dst);
    dst_override(g->hdr.dst);
    memcpy(g->hdr.src, s->mac, 6);
    g->hdr.appid = appid;
    snprintf(g->gocbref, sizeof g->gocbref, "%s", gocbref);
    snprintf(g->datset, sizeof g->datset, "%s", datset);
    snprintf(g->goid, sizeof g->goid, "%s", goid);
    goose_utc_from_ns(now_unix_ns(), g->t);
    g->confrev = 1;
    g->stnum = 1;
    g->tal_ms = 2010;
}

static int send_goose(rawsock *s, goose_frame *g, int repeats)
{
    uint8_t buf[SV_FRAME_MAX];
    for (int i = 0; i < repeats; i++) {
        g->sqnum = (uint32_t)i;
        int n = goose_encode(g, buf, sizeof buf);
        if (n < 0 || rawsock_send(s, buf, (size_t)n) < 0) {
            fprintf(stderr, "send failed (%d)\n", n);
            return 1;
        }
        struct timespec d = { 0, 20 * 1000000L };
        nanosleep(&d, NULL);
    }
    printf("sent %d GOOSE frame(s) appid=0x%04x gocbRef=%s\n", repeats, g->hdr.appid, g->gocbref);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: inject <iface> sv|trip|vpres|bkr|flood ...\n");
        return 2;
    }
    rawsock s;
    if (rawsock_open(&s, argv[1], 0) < 0) {
        return 1;
    }
    const char *mode = argv[2];
    if (strcmp(mode, "sv") == 0 && argc >= 4) {
        long count = atol(argv[3]);
        sv_frame f;
        memset(&f, 0, sizeof f);
        f.hdr.appid = argc > 4 ? (uint16_t)strtoul(argv[4], NULL, 0) : (uint16_t)(SV_APPID_BASE + 1);
        sv_feeder_mac((uint8_t)(f.hdr.appid & 0xFF), f.hdr.dst);
        dst_override(f.hdr.dst);
        memcpy(f.hdr.src, s.mac, 6);
        f.n_asdu = 1;
        snprintf(f.asdu[0].svid, sizeof f.asdu[0].svid, "%s", argc > 5 ? argv[5] : "MIDAIR_F1");
        f.asdu[0].confrev = 1;
        f.asdu[0].smpsynch = 1;
        uint8_t buf[SV_FRAME_MAX];
        struct timespec next;
        clock_gettime(CLOCK_MONOTONIC, &next);
        for (long i = 0; i < count; i++) {
            int32_t v[8] = { (int32_t)(1000 + i), -2000, 3000, 0, 23000, -11500, -11500, 0 };
            uint32_t q[8] = { 0 };
            f.asdu[0].smpcnt = (uint16_t)(i % 4000);
            sv_pack_92le(&f.asdu[0], v, q);
            int n = sv_encode(&f, buf, sizeof buf);
            if (n < 0 || rawsock_send(&s, buf, (size_t)n) < 0) {
                fprintf(stderr, "send failed\n");
                return 1;
            }
            mt_ts_add_ns(&next, 250000);
            clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
        }
        printf("sent %ld SV frames appid=0x%04x svID=%s\n", count, f.hdr.appid, f.asdu[0].svid);
        return 0;
    }
    if (strcmp(mode, "trip") == 0 && argc >= 4) {
        goose_frame g;
        goose_base(&g, &s, argc > 4 ? (uint16_t)strtoul(argv[4], NULL, 0) : GOOSE_APPID_TRIP,
                   argc > 5 ? argv[5] : "MIDAIRRelay/LLN0$GO$gcbTrip", "MIDAIRRelay/LLN0$TRIP", "TRIP");
        ds_trip t = { (uint8_t)strtoul(argv[3], NULL, 0), 0 };
        ds_trip_put(&g, &t);
        return send_goose(&s, &g, 3);
    }
    if (strcmp(mode, "vpres") == 0 && argc >= 6) {
        int feeder = atoi(argv[3]), node = atoi(argv[4]);
        goose_frame g;
        goose_base(&g, &s, GOOSE_APPID_VPRES(feeder, node), "MIDAIRFarEnd/LLN0$GO$gcbVpres", "MIDAIRFarEnd/LLN0$VPRES",
                   "VPRES");
        ds_vpres v = { (uint8_t)strtoul(argv[5], NULL, 0), { 230000, 230000, 230000 } };
        ds_vpres_put(&g, &v);
        return send_goose(&s, &g, 1);
    }
    if (strcmp(mode, "bkr") == 0 && argc >= 4) {
        goose_frame g;
        goose_base(&g, &s, GOOSE_APPID_BKR, "MIDAIRBreaker/LLN0$GO$gcbBkr", "MIDAIRBreaker/LLN0$BKR", "BKR");
        ds_bkr b = { (uint8_t)strtoul(argv[3], NULL, 0), true };
        ds_bkr_put(&g, &b);
        return send_goose(&s, &g, 1);
    }
    if (strcmp(mode, "flood") == 0 && argc >= 5) {
        double rate = atof(argv[3]), secs = atof(argv[4]);
        uint8_t junk[128];
        uint64_t x = 0x243F6A8885A308D3ull;
        uint64_t period = (uint64_t)(1e9 / rate);
        uint64_t t0 = mt_now_ns(), next = t0, sent = 0;
        while (mt_now_ns() - t0 < (uint64_t)(secs * 1e9)) {
            for (size_t i = 0; i < sizeof junk; i++) {
                x ^= x << 13;
                x ^= x >> 7;
                x ^= x << 17;
                junk[i] = (uint8_t)x;
            }
            goose_mac(1, junk);
            memcpy(junk + 6, s.mac, 6);
            junk[12] = 0x88;
            junk[13] = 0xB8;
            if (rawsock_send(&s, junk, 64 + (x % 64)) == 0) {
                sent++;
            }
            next += period;
            while (mt_now_ns() < next) {
            }
        }
        printf("flood: sent %llu junk frames in %.1f s\n", (unsigned long long)sent, secs);
        return 0;
    }
    fprintf(stderr, "bad arguments\n");
    return 2;
}
