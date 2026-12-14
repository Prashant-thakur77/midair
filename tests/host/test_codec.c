/* Golden-frame and round-trip tests for the SV and GOOSE codecs and CRC32. */
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "crc32.h"
#include "goose.h"
#include "sv.h"

static const uint8_t SRC[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x01 };

static void build_sv(sv_frame *f)
{
    memset(f, 0, sizeof *f);
    sv_feeder_mac(1, f->hdr.dst);
    memcpy(f->hdr.src, SRC, 6);
    f->hdr.appid = SV_APPID_BASE + 1;
    f->n_asdu = 1;
    strcpy(f->asdu[0].svid, "MIDAIR_F1");
    f->asdu[0].smpcnt = 3999;
    f->asdu[0].confrev = 1;
    f->asdu[0].smpsynch = 2;
    int32_t v[8] = { 1000, -2000, 3000, -4, 23094, -11547, -11547, 7 };
    uint32_t q[8] = { 0, 0, 0, SV_Q_TEST, 0, 0, 0, SV_Q_TEST };
    sv_pack_92le(&f->asdu[0], v, q);
}

/* Expected bytes assembled by hand from IEC 61850-9-2 / 9-2LE. */
static size_t golden_sv(uint8_t *g)
{
    size_t n = 0;
    const uint8_t head[] = {
        0x01, 0x0C, 0xCD, 0x04, 0x00, 0x01, 0x02, 0x00, 0x00, 0x00, 0x00, 0x01, 0x88, 0xBA,
        0x40, 0x01, 0x00, 0x6B, 0x00, 0x00, 0x00, 0x00,
        0x60, 0x61, 0x80, 0x01, 0x01, 0xA2, 0x5C, 0x30, 0x5A,
        0x80, 0x09, 'M', 'I', 'D', 'A', 'I', 'R', '_', 'F', '1',
        0x82, 0x02, 0x0F, 0x9F,
        0x83, 0x04, 0x00, 0x00, 0x00, 0x01,
        0x85, 0x01, 0x02,
        0x87, 0x40 };
    memcpy(g, head, sizeof head);
    n = sizeof head;
    const int32_t v[8] = { 1000, -2000, 3000, -4, 23094, -11547, -11547, 7 };
    const uint32_t q[8] = { 0, 0, 0, 0x800, 0, 0, 0, 0x800 };
    for (int i = 0; i < 8; i++) {
        uint32_t u = (uint32_t)v[i];
        g[n++] = (uint8_t)(u >> 24); g[n++] = (uint8_t)(u >> 16); g[n++] = (uint8_t)(u >> 8); g[n++] = (uint8_t)u;
        g[n++] = (uint8_t)(q[i] >> 24); g[n++] = (uint8_t)(q[i] >> 16); g[n++] = (uint8_t)(q[i] >> 8); g[n++] = (uint8_t)q[i];
    }
    return n;
}

static void test_sv_golden(void)
{
    sv_frame f, d;
    uint8_t buf[SV_FRAME_MAX], g[256];
    build_sv(&f);
    int len = sv_encode(&f, buf, sizeof buf);
    size_t glen = golden_sv(g);
    CHECK(len == 121);
    CHECK((size_t)len == glen);
    CHECK(memcmp(buf, g, glen) == 0);

    CHECK(sv_decode(buf, (size_t)len, &d) == SV_OK);
    CHECK(d.n_asdu == 1 && d.hdr.appid == 0x4001 && d.asdu[0].smpcnt == 3999);
    CHECK(strcmp(d.asdu[0].svid, "MIDAIR_F1") == 0);
    int32_t v[8];
    uint32_t q[8];
    CHECK(sv_unpack_92le(&d.asdu[0], v, q) == 0);
    CHECK(v[1] == -2000 && v[4] == 23094 && q[3] == SV_Q_TEST);

    uint16_t appid = 0, cnt = 0;
    int32_t fv[8];
    uint32_t fq[8];
    CHECK(sv_decode_92le_fast(buf, (size_t)len, &appid, &cnt, fv, fq) == SV_OK);
    CHECK(appid == 0x4001 && cnt == 3999 && fv[2] == 3000 && fv[7] == 7);
    /* Ethernet minimum-size padding after the APDU must be ignored. */
    uint8_t padded[200];
    memcpy(padded, buf, (size_t)len);
    memset(padded + len, 0xEE, sizeof padded - (size_t)len);
    CHECK(sv_decode(padded, sizeof padded, &d) == SV_OK);
}

static void test_sv_vlan_and_multi(void)
{
    sv_frame f, d;
    uint8_t buf[SV_FRAME_MAX];
    build_sv(&f);
    f.hdr.vlan = true;
    f.hdr.vlan_tci = (4u << 13) | 0;
    f.hdr.simulation = true;
    f.n_asdu = 3;
    f.asdu[1] = f.asdu[0];
    f.asdu[1].smpcnt = 0;
    f.asdu[2] = f.asdu[0];
    f.asdu[2].smpcnt = 1;
    int len = sv_encode(&f, buf, sizeof buf);
    CHECK(len > 0);
    CHECK(buf[12] == 0x81 && buf[13] == 0x00 && buf[16] == 0x88 && buf[17] == 0xBA);
    CHECK(sv_decode(buf, (size_t)len, &d) == SV_OK);
    CHECK(d.hdr.vlan && d.hdr.simulation && d.n_asdu == 3 && d.asdu[2].smpcnt == 1);
    uint16_t a, c;
    int32_t v[8];
    uint32_t q[8];
    CHECK(sv_decode_92le_fast(buf, (size_t)len, &a, &c, v, q) == SV_ERR_COUNT);
}

static void test_sv_rejects(void)
{
    sv_frame f, d;
    uint8_t buf[SV_FRAME_MAX];
    build_sv(&f);
    int len = sv_encode(&f, buf, sizeof buf);
    /* every truncation is rejected */
    for (int cut = 0; cut < len; cut++) {
        CHECK(sv_decode(buf, (size_t)cut, &d) < 0);
    }
    uint8_t bad[SV_FRAME_MAX];
    memcpy(bad, buf, (size_t)len);
    bad[13] = 0xB8; /* GOOSE ethertype */
    CHECK(sv_decode(bad, (size_t)len, &d) == SV_ERR_ETHERTYPE);
    memcpy(bad, buf, (size_t)len);
    bad[17] = 0xFF; /* length beyond the buffer */
    CHECK(sv_decode(bad, (size_t)len, &d) == SV_ERR_LENGTH);
    memcpy(bad, buf, (size_t)len);
    bad[26] = 2; /* noASDU says 2 but only 1 present */
    CHECK(sv_decode(bad, (size_t)len, &d) == SV_ERR_COUNT);
    memcpy(bad, buf, (size_t)len);
    bad[23] = 0x84; /* long-form length with 4 bytes */
    CHECK(sv_decode(bad, (size_t)len, &d) < 0);
    memcpy(bad, buf, (size_t)len);
    bad[33] = 0x00; /* NUL inside svID (VisibleString) */
    CHECK(sv_decode(bad, (size_t)len, &d) == SV_ERR_FIELD);
    CHECK(sv_encode(&f, buf, 50) == SV_ERR_SPACE);
}

static void build_goose(goose_frame *g)
{
    memset(g, 0, sizeof *g);
    goose_mac(1, g->hdr.dst);
    memcpy(g->hdr.src, SRC, 6);
    g->hdr.appid = GOOSE_APPID_TRIP;
    strcpy(g->gocbref, "MIDAIRRelay/LLN0$GO$gcbTrip");
    strcpy(g->datset, "MIDAIRRelay/LLN0$TRIP");
    strcpy(g->goid, "TRIP");
    goose_utc_from_ns(1765000000123456789ull, g->t);
    g->confrev = 1;
    ds_trip t = { .trip = 0x05, .close_permit = 0x80 };
    ds_trip_put(g, &t);
    g->stnum = 7;
    g->sqnum = 0;
    g->tal_ms = 14;
}

static void test_goose_golden(void)
{
    goose_frame g, d;
    uint8_t buf[SV_FRAME_MAX];
    build_goose(&g);
    int len = goose_encode(&g, buf, sizeof buf);
    CHECK(len > 0);
    const uint8_t pre[] = { 0x88, 0xB8, 0x00, 0x01 };
    CHECK(memcmp(buf + 12, pre, 4) == 0);
    /* goosePdu tag and first field */
    CHECK(buf[22] == 0x61);
    size_t p = 24;
    CHECK(buf[p] == 0x80 && buf[p + 1] == strlen(g.gocbref));
    /* allData: two 8-bit bit-strings, F1+F3 trip = 0xA0, F8 permit = 0x01 */
    const uint8_t tail[] = { 0x8A, 0x01, 0x02, 0xAB, 0x08, 0x84, 0x02, 0x00, 0xA0, 0x84, 0x02, 0x00, 0x01 };
    CHECK(memcmp(buf + len - sizeof tail, tail, sizeof tail) == 0);
    CHECK(goose_decode(buf, (size_t)len, &d) == GOOSE_OK);
    ds_trip t;
    CHECK(ds_trip_get(&d, &t) == GOOSE_OK && t.trip == 0x05 && t.close_permit == 0x80);
    CHECK(d.stnum == 7 && d.tal_ms == 14 && strcmp(d.goid, "TRIP") == 0);
    uint64_t ns = goose_utc_to_ns(d.t);
    CHECK(ns / 1000000000ull == 1765000000ull);
    CHECK_NEAR((double)(ns % 1000000000ull), 123456789.0, 60.0);
    for (int cut = 0; cut < len; cut++) {
        CHECK(goose_decode(buf, (size_t)cut, &d) < 0);
    }
}

static void test_goose_datasets(void)
{
    goose_frame g, d;
    uint8_t buf[SV_FRAME_MAX];
    build_goose(&g);
    ds_vpres v = { .present = 0x5, .rms_mv = { 230000, -1, 0 } };
    ds_vpres_put(&g, &v);
    int len = goose_encode(&g, buf, sizeof buf);
    CHECK(len > 0 && goose_decode(buf, (size_t)len, &d) == GOOSE_OK);
    ds_vpres v2;
    CHECK(ds_vpres_get(&d, &v2) == GOOSE_OK && v2.present == 0x5 && v2.rms_mv[0] == 230000 && v2.rms_mv[1] == -1);
    ds_trip t;
    CHECK(ds_trip_get(&d, &t) == GOOSE_ERR_DATASET);

    ds_bkr b = { .closed = 0xFE, .healthy = true };
    ds_bkr_put(&g, &b);
    len = goose_encode(&g, buf, sizeof buf);
    ds_bkr b2;
    CHECK(goose_decode(buf, (size_t)len, &d) == GOOSE_OK && ds_bkr_get(&d, &b2) == GOOSE_OK);
    CHECK(b2.closed == 0xFE && b2.healthy);

    ds_probe pr = { .probe = 0x02 };
    ds_probe_put(&g, &pr);
    g.goid[0] = '\0';
    len = goose_encode(&g, buf, sizeof buf);
    ds_probe pr2;
    CHECK(goose_decode(buf, (size_t)len, &d) == GOOSE_OK && ds_probe_get(&d, &pr2) == GOOSE_OK && pr2.probe == 2);

    /* other primitive types pass through as raw bytes (e.g. BinaryTime 0x8C) */
    g.n_data = 2;
    g.data[0].type = GD_INT;
    g.data[0].v.i = 1234;
    g.data[1].type = GD_RAW;
    g.data[1].v.raw.tag = 0x8C;
    g.data[1].v.raw.len = 6;
    memcpy(g.data[1].v.raw.bytes, "\x01\x02\x03\x04\x05\x06", 6);
    len = goose_encode(&g, buf, sizeof buf);
    CHECK(goose_decode(buf, (size_t)len, &d) == GOOSE_OK && d.data[1].type == GD_RAW && d.data[1].v.raw.tag == 0x8C &&
          d.data[1].v.raw.len == 6 && d.data[1].v.raw.bytes[5] == 6);
    g.data[1].v.raw.tag = 0xA2; /* constructed: rejected */
    CHECK(goose_encode(&g, buf, sizeof buf) == GOOSE_ERR_FIELD);
    g.data[1].v.raw.tag = 0x8C;

    /* uint edge values round-trip */
    g.stnum = 0xFFFFFFFFu;
    g.sqnum = 0x80;
    len = goose_encode(&g, buf, sizeof buf);
    CHECK(goose_decode(buf, (size_t)len, &d) == GOOSE_OK && d.stnum == 0xFFFFFFFFu && d.sqnum == 0x80);
}

static void test_goose_retx(void)
{
    goose_retx r;
    goose_frame f;
    memset(&f, 0, sizeof f);
    uint64_t t = 1000000000ull;
    goose_retx_init(&r, 1000, t);
    goose_retx_change(&r, t);
    CHECK(goose_retx_due(&r, t));
    uint32_t expect[] = { 2, 4, 8, 16, 32, 64, 128, 256, 512, 1000, 1000 };
    for (unsigned i = 0; i < sizeof expect / sizeof expect[0]; i++) {
        goose_retx_sent(&r, &f, t);
        CHECK(f.sqnum == i && f.stnum == 2);
        CHECK(f.tal_ms == 2 * expect[i] + 10);
        CHECK(!goose_retx_due(&r, t + (uint64_t)expect[i] * 1000000ull - 1));
        t += (uint64_t)expect[i] * 1000000ull;
        CHECK(goose_retx_due(&r, t));
    }
    goose_retx_change(&r, t);
    goose_retx_sent(&r, &f, t);
    CHECK(f.stnum == 3 && f.sqnum == 0 && f.tal_ms == 14);
}

static void test_crc32(void)
{
    CHECK(crc32_update(0, "123456789", 9) == 0xCBF43926u);
    uint32_t c = crc32_update(0, "1234", 4);
    CHECK(crc32_update(c, "56789", 5) == 0xCBF43926u);
    CHECK(crc32_update(0, "", 0) == 0);
}

int main(void)
{
    test_sv_golden();
    test_sv_vlan_and_multi();
    test_sv_rejects();
    test_goose_golden();
    test_goose_datasets();
    test_goose_retx();
    test_crc32();
    return check_report("test_codec");
}
