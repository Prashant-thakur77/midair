/* Fuzz targets for the SV and GOOSE decoders (libFuzzer-compatible entry point).
 * Each input is decoded; anything that decodes is re-encoded and decoded again,
 * and the two decodes must agree. Out-of-bounds reads are caught by ASan. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "goose.h"
#include "sv.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static void must(int cond)
{
    if (!cond) {
        abort();
    }
}

static void fuzz_sv(const uint8_t *data, size_t size)
{
    sv_frame f, g;
    uint8_t buf[SV_FRAME_MAX * 2];
    /* Copy into an exact-size heap block so ASan sees any overread. */
    uint8_t *in = malloc(size ? size : 1);
    memcpy(in, data, size);
    if (sv_decode(in, size, &f) == SV_OK) {
        int len = sv_encode(&f, buf, sizeof buf);
        must(len > 0);
        must(sv_decode(buf, (size_t)len, &g) == SV_OK);
        must(g.n_asdu == f.n_asdu && g.hdr.appid == f.hdr.appid);
        for (int i = 0; i < f.n_asdu; i++) {
            must(g.asdu[i].smpcnt == f.asdu[i].smpcnt);
            must(g.asdu[i].seqdata_len == f.asdu[i].seqdata_len);
            must(memcmp(g.asdu[i].seqdata, f.asdu[i].seqdata, f.asdu[i].seqdata_len) == 0);
        }
    }
    uint16_t a, c;
    int32_t v[8];
    uint32_t q[8];
    (void)sv_decode_92le_fast(in, size, &a, &c, v, q);
    free(in);
}

static void fuzz_goose(const uint8_t *data, size_t size)
{
    goose_frame f, g;
    uint8_t buf[SV_FRAME_MAX * 2];
    uint8_t *in = malloc(size ? size : 1);
    memcpy(in, data, size);
    if (goose_decode(in, size, &f) == GOOSE_OK) {
        int len = goose_encode(&f, buf, sizeof buf);
        must(len > 0);
        must(goose_decode(buf, (size_t)len, &g) == GOOSE_OK);
        must(g.stnum == f.stnum && g.sqnum == f.sqnum && g.n_data == f.n_data);
        must(strcmp(g.gocbref, f.gocbref) == 0);
        for (int i = 0; i < f.n_data; i++) {
            must(g.data[i].type == f.data[i].type);
        }
        ds_trip t;
        ds_bkr b;
        ds_vpres vp;
        ds_probe p;
        (void)ds_trip_get(&f, &t);
        (void)ds_bkr_get(&f, &b);
        (void)ds_vpres_get(&f, &vp);
        (void)ds_probe_get(&f, &p);
    }
    free(in);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
#if defined(FUZZ_SV)
    fuzz_sv(data, size);
#elif defined(FUZZ_GOOSE)
    fuzz_goose(data, size);
#else
#error "define FUZZ_SV or FUZZ_GOOSE"
#endif
    return 0;
}
