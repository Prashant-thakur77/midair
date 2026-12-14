/* Capture SV and GOOSE frames on an interface and decode them with MIDAIR's codecs.
 *   capture <iface> <seconds> [max-frames] [pcap-out]
 * Prints one line per frame (first 20 of each kind, then counts) and a summary. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "goose.h"
#include "rawsock.h"
#include "sv.h"
#include "timeutil.h"

static void pcap_header(FILE *f)
{
    uint32_t h[6] = { 0xa1b2c3d4u, 0x00040002u, 0, 0, 65535, 1 };
    fwrite(h, 4, 6, f);
}

static void pcap_record(FILE *f, const uint8_t *b, int n)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    uint32_t r[4] = { (uint32_t)ts.tv_sec, (uint32_t)(ts.tv_nsec / 1000), (uint32_t)n, (uint32_t)n };
    fwrite(r, 4, 4, f);
    fwrite(b, 1, (size_t)n, f);
}

static void print_data(const goose_frame *g)
{
    printf("  allData:");
    for (int i = 0; i < g->n_data; i++) {
        const goose_data *d = &g->data[i];
        switch (d->type) {
        case GD_BOOL: printf(" bool(%d)", d->v.b); break;
        case GD_BITS: printf(" bits%u(0x%x)", d->nbits, d->v.bits); break;
        case GD_INT: printf(" int(%d)", d->v.i); break;
        case GD_UINT: printf(" uint(%u)", d->v.u); break;
        case GD_RAW: printf(" raw(tag=0x%02x,len=%u)", d->v.raw.tag, d->v.raw.len); break;
        }
    }
    printf("\n");
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: capture <iface> <seconds> [max-frames] [pcap-out]\n");
        return 2;
    }
    rawsock s;
    if (rawsock_open(&s, argv[1], 1) < 0) {
        return 1;
    }
    double secs = atof(argv[2]);
    long maxf = argc > 3 ? atol(argv[3]) : 0;
    FILE *pc = NULL;
    if (argc > 4) {
        pc = fopen(argv[4], "wb");
        if (pc) {
            pcap_header(pc);
        }
    }
    uint64_t t0 = mt_now_ns();
    long n_sv = 0, n_goose = 0, n_bad = 0, n_other = 0;
    uint8_t buf[2048];
    static sv_frame sv;
    static goose_frame g;
    while (mt_now_ns() - t0 < (uint64_t)(secs * 1e9) && (maxf == 0 || n_sv + n_goose < maxf)) {
        int n = rawsock_recv(&s, buf, sizeof buf, 100);
        if (n <= 0) {
            continue;
        }
        if (pc) {
            pcap_record(pc, buf, n);
        }
        int rc;
        if ((rc = sv_decode(buf, (size_t)n, &sv)) == SV_OK) {
            if (n_sv++ < 20) {
                printf("SV appid=0x%04x noASDU=%u", sv.hdr.appid, sv.n_asdu);
                for (int i = 0; i < sv.n_asdu; i++) {
                    printf(" [svID=%s smpCnt=%u confRev=%u smpSynch=%u seqData=%uB]", sv.asdu[i].svid, sv.asdu[i].smpcnt,
                           sv.asdu[i].confrev, sv.asdu[i].smpsynch, sv.asdu[i].seqdata_len);
                }
                int32_t v[8];
                uint32_t q[8];
                if (sv_unpack_92le(&sv.asdu[0], v, q) == 0) {
                    printf(" values=%d,%d,%d,%d,%d,%d,%d,%d", v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
                }
                printf("\n");
            }
        } else if (rc != SV_ERR_ETHERTYPE && rc != SV_ERR_SHORT) {
            n_bad++;
            printf("SV decode error %d\n", rc);
        } else if ((rc = goose_decode(buf, (size_t)n, &g)) == GOOSE_OK) {
            if (n_goose++ < 20) {
                printf("GOOSE appid=0x%04x gocbRef=%s datSet=%s goID=%s stNum=%u sqNum=%u TAL=%u confRev=%u entries=%u\n",
                       g.hdr.appid, g.gocbref, g.datset, g.goid, g.stnum, g.sqnum, g.tal_ms, g.confrev, g.n_data);
                print_data(&g);
            }
        } else if (rc != GOOSE_ERR_ETHERTYPE && rc != GOOSE_ERR_SHORT) {
            n_bad++;
            if (n_bad < 20) {
                printf("GOOSE decode error %d\n", rc);
            }
        } else {
            n_other++;
        }
    }
    if (pc) {
        fclose(pc);
    }
    printf("summary: sv=%ld goose=%ld rejected=%ld other=%ld\n", n_sv, n_goose, n_bad, n_other);
    return 0;
}
