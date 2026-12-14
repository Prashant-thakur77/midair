/* Write valid SV and GOOSE frames as fuzz seeds. Usage: make_seeds <sv-dir> <goose-dir> */
#include <stdio.h>
#include <string.h>

#include "goose.h"
#include "sv.h"

static void put(const char *dir, const char *name, const uint8_t *b, int n)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (f) {
        fwrite(b, 1, (size_t)n, f);
        fclose(f);
    }
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        return 2;
    }
    uint8_t buf[SV_FRAME_MAX];
    sv_frame s;
    memset(&s, 0, sizeof s);
    sv_feeder_mac(1, s.hdr.dst);
    s.hdr.appid = 0x4001;
    s.n_asdu = 1;
    strcpy(s.asdu[0].svid, "MIDAIR_F1");
    s.asdu[0].smpcnt = 17;
    s.asdu[0].confrev = 1;
    s.asdu[0].smpsynch = 1;
    int32_t v[8] = { 100, -200, 300, 0, 23000, -11500, -11500, 0 };
    uint32_t q[8] = { 0 };
    sv_pack_92le(&s.asdu[0], v, q);
    put(argv[1], "sv_plain", buf, sv_encode(&s, buf, sizeof buf));
    s.hdr.vlan = true;
    s.hdr.vlan_tci = 0x8000;
    s.n_asdu = 2;
    s.asdu[1] = s.asdu[0];
    put(argv[1], "sv_vlan_2asdu", buf, sv_encode(&s, buf, sizeof buf));

    goose_frame g;
    memset(&g, 0, sizeof g);
    goose_mac(1, g.hdr.dst);
    g.hdr.appid = GOOSE_APPID_TRIP;
    strcpy(g.gocbref, "MIDAIRRelay/LLN0$GO$gcbTrip");
    strcpy(g.datset, "MIDAIRRelay/LLN0$TRIP");
    strcpy(g.goid, "TRIP");
    ds_trip t = { 1, 0 };
    ds_trip_put(&g, &t);
    put(argv[2], "goose_trip", buf, goose_encode(&g, buf, sizeof buf));
    ds_vpres vp = { 7, { 230000, 229000, 231000 } };
    ds_vpres_put(&g, &vp);
    put(argv[2], "goose_vpres", buf, goose_encode(&g, buf, sizeof buf));
    ds_bkr b = { 0xFF, true };
    ds_bkr_put(&g, &b);
    g.hdr.vlan = true;
    put(argv[2], "goose_bkr_vlan", buf, goose_encode(&g, buf, sizeof buf));
    return 0;
}
