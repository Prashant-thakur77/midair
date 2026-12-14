#include "sv.h"

#include <string.h>

#include "ber.h"

static void put_be16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static uint16_t get_be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static void put_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t get_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

void sv_feeder_mac(uint8_t feeder, uint8_t mac[6])
{
    static const uint8_t base[6] = { 0x01, 0x0C, 0xCD, 0x04, 0x00, 0x00 };
    memcpy(mac, base, 6);
    mac[5] = feeder;
}

int eth61850_put_hdr(uint8_t *buf, size_t cap, const eth61850_hdr *h, uint16_t ethertype)
{
    size_t need = 14 + (h->vlan ? 4 : 0) + 8;
    if (cap < need) {
        return SV_ERR_SPACE;
    }
    memcpy(buf, h->dst, 6);
    memcpy(buf + 6, h->src, 6);
    size_t p = 12;
    if (h->vlan) {
        put_be16(buf + p, 0x8100);
        put_be16(buf + p + 2, h->vlan_tci);
        p += 4;
    }
    put_be16(buf + p, ethertype);
    p += 2;
    put_be16(buf + p, h->appid);
    put_be16(buf + p + 2, 0);                       /* length, patched later */
    put_be16(buf + p + 4, h->simulation ? 0x8000 : 0);
    put_be16(buf + p + 6, 0);
    return (int)(p + 8);
}

void eth61850_set_len(uint8_t *buf, const eth61850_hdr *h, size_t apdu_len)
{
    size_t p = 14 + (h->vlan ? 4 : 0);
    put_be16(buf + p + 2, (uint16_t)(8 + apdu_len));
}

int eth61850_get_hdr(const uint8_t *buf, size_t len, uint16_t want_ethertype, eth61850_hdr *h,
                     size_t *apdu_off, size_t *apdu_len)
{
    if (len < 14 + 8) {
        return SV_ERR_SHORT;
    }
    memcpy(h->dst, buf, 6);
    memcpy(h->src, buf + 6, 6);
    size_t p = 12;
    uint16_t et = get_be16(buf + p);
    h->vlan = false;
    h->vlan_tci = 0;
    if (et == 0x8100) {
        if (len < 18 + 8) {
            return SV_ERR_SHORT;
        }
        h->vlan = true;
        h->vlan_tci = get_be16(buf + p + 2);
        p += 4;
        et = get_be16(buf + p);
    }
    if (et != want_ethertype) {
        return SV_ERR_ETHERTYPE;
    }
    p += 2;
    h->appid = get_be16(buf + p);
    uint16_t l = get_be16(buf + p + 2);
    h->simulation = (get_be16(buf + p + 4) & 0x8000) != 0;
    if (l < 8 || (size_t)l > len - p) {
        return SV_ERR_LENGTH;
    }
    *apdu_off = p + 8;
    *apdu_len = (size_t)l - 8;
    return SV_OK;
}

void sv_pack_92le(sv_asdu *a, const int32_t value[SV_NVALUES], const uint32_t quality[SV_NVALUES])
{
    for (int i = 0; i < SV_NVALUES; i++) {
        put_be32(a->seqdata + 8 * i, (uint32_t)value[i]);
        put_be32(a->seqdata + 8 * i + 4, quality[i]);
    }
    a->seqdata_len = SV_SEQDATA_92LE;
}

int sv_unpack_92le(const sv_asdu *a, int32_t value[SV_NVALUES], uint32_t quality[SV_NVALUES])
{
    if (a->seqdata_len != SV_SEQDATA_92LE) {
        return -1;
    }
    for (int i = 0; i < SV_NVALUES; i++) {
        value[i] = (int32_t)get_be32(a->seqdata + 8 * i);
        quality[i] = get_be32(a->seqdata + 8 * i + 4);
    }
    return 0;
}

static size_t asdu_body_len(const sv_asdu *a)
{
    size_t idlen = strnlen(a->svid, SV_SVID_MAX);
    return (1 + ber_len_size(idlen) + idlen) + 4 + 6 + 3 +
           (1 + ber_len_size(a->seqdata_len) + a->seqdata_len);
}

int sv_encode(const sv_frame *f, uint8_t *buf, size_t cap)
{
    if (f->n_asdu < 1 || f->n_asdu > SV_MAX_ASDU) {
        return SV_ERR_COUNT;
    }
    int h = eth61850_put_hdr(buf, cap, &f->hdr, SV_ETHERTYPE);
    if (h < 0) {
        return h;
    }
    size_t seq_len = 0;
    for (int i = 0; i < f->n_asdu; i++) {
        if (f->asdu[i].seqdata_len > SV_MAX_SEQDATA) {
            return SV_ERR_FIELD;
        }
        size_t b = asdu_body_len(&f->asdu[i]);
        seq_len += 1 + ber_len_size(b) + b;
    }
    size_t inner = 3 /* noASDU */ + 1 + ber_len_size(seq_len) + seq_len;

    ber_writer w;
    ber_w_init(&w, buf + h, cap - (size_t)h);
    ber_w_tl(&w, 0x60, inner);                         /* savPdu */
    ber_w_tl(&w, 0x80, 1);                             /* noASDU */
    ber_w_byte(&w, f->n_asdu);
    ber_w_tl(&w, 0xA2, seq_len);                       /* seqASDU */
    for (int i = 0; i < f->n_asdu; i++) {
        const sv_asdu *a = &f->asdu[i];
        size_t idlen = strnlen(a->svid, SV_SVID_MAX);
        ber_w_tl(&w, 0x30, asdu_body_len(a));          /* ASDU */
        ber_w_str(&w, 0x80, a->svid, idlen);           /* svID */
        ber_w_fixed_u(&w, 0x82, a->smpcnt, 2);         /* smpCnt */
        ber_w_fixed_u(&w, 0x83, a->confrev, 4);        /* confRev */
        ber_w_fixed_u(&w, 0x85, a->smpsynch, 1);       /* smpSynch */
        ber_w_tl(&w, 0x87, a->seqdata_len);            /* seqData */
        ber_w_bytes(&w, a->seqdata, a->seqdata_len);
    }
    if (w.overflow) {
        return SV_ERR_SPACE;
    }
    eth61850_set_len(buf, &f->hdr, w.pos);
    return h + (int)w.pos;
}

static int decode_asdu(const uint8_t *buf, size_t off, size_t len, sv_asdu *a)
{
    ber_reader r = { buf, off, off + len };
    bool have_id = false, have_cnt = false, have_rev = false, have_sync = false, have_data = false;
    memset(a->svid, 0, sizeof a->svid);
    while (r.pos < r.end) {
        uint8_t tag;
        size_t vp, vl;
        if (ber_r_tlv(&r, &tag, &vp, &vl) < 0) {
            return SV_ERR_BER;
        }
        uint32_t u;
        switch (tag) {
        case 0x80: /* svID */
            if (vl == 0 || vl > SV_SVID_MAX || ber_check_visible(buf + vp, vl) < 0) {
                return SV_ERR_FIELD;
            }
            memcpy(a->svid, buf + vp, vl);
            have_id = true;
            break;
        case 0x81: /* datSet (optional) */
        case 0x84: /* refrTm (optional) */
        case 0x86: /* smpRate (optional) */
        case 0x88: /* smpMod (optional) */
        case 0x89: /* gmIdentity (optional) */
            break;
        case 0x82:
            if (vl != 2 || ber_dec_fixed_u(buf + vp, vl, &u) < 0) {
                return SV_ERR_FIELD;
            }
            a->smpcnt = (uint16_t)u;
            have_cnt = true;
            break;
        case 0x83:
            if (vl != 4 || ber_dec_fixed_u(buf + vp, vl, &u) < 0) {
                return SV_ERR_FIELD;
            }
            a->confrev = u;
            have_rev = true;
            break;
        case 0x85:
            if (vl != 1) {
                return SV_ERR_FIELD;
            }
            a->smpsynch = buf[vp];
            have_sync = true;
            break;
        case 0x87:
            if (vl > SV_MAX_SEQDATA) {
                return SV_ERR_FIELD;
            }
            memcpy(a->seqdata, buf + vp, vl);
            a->seqdata_len = (uint16_t)vl;
            have_data = true;
            break;
        default:
            return SV_ERR_TAG;
        }
    }
    if (!(have_id && have_cnt && have_rev && have_sync && have_data)) {
        return SV_ERR_FIELD;
    }
    return SV_OK;
}

int sv_decode(const uint8_t *buf, size_t len, sv_frame *out)
{
    size_t off, alen;
    int rc = eth61850_get_hdr(buf, len, SV_ETHERTYPE, &out->hdr, &off, &alen);
    if (rc < 0) {
        return rc;
    }
    ber_reader r = { buf, off, off + alen };
    uint8_t tag;
    size_t vp, vl;
    if (ber_r_tlv(&r, &tag, &vp, &vl) < 0) {
        return SV_ERR_BER;
    }
    if (tag != 0x60) {
        return SV_ERR_TAG;
    }
    ber_reader pdu = { buf, vp, vp + vl };
    bool have_no = false;
    uint32_t no = 0;
    out->n_asdu = 0;
    while (pdu.pos < pdu.end) {
        if (ber_r_tlv(&pdu, &tag, &vp, &vl) < 0) {
            return SV_ERR_BER;
        }
        if (tag == 0x80) {
            if (ber_dec_uint(buf + vp, vl, &no) < 0 || no < 1 || no > SV_MAX_ASDU) {
                return SV_ERR_COUNT;
            }
            have_no = true;
        } else if (tag == 0x81) {
            /* security (optional, unused) */
        } else if (tag == 0xA2) {
            if (!have_no) {
                return SV_ERR_FIELD;
            }
            ber_reader seq = { buf, vp, vp + vl };
            while (seq.pos < seq.end) {
                size_t ap, al;
                if (ber_r_tlv(&seq, &tag, &ap, &al) < 0) {
                    return SV_ERR_BER;
                }
                if (tag != 0x30) {
                    return SV_ERR_TAG;
                }
                if (out->n_asdu >= no) {
                    return SV_ERR_COUNT;
                }
                rc = decode_asdu(buf, ap, al, &out->asdu[out->n_asdu]);
                if (rc < 0) {
                    return rc;
                }
                out->n_asdu++;
            }
        } else {
            return SV_ERR_TAG;
        }
    }
    if (!have_no || out->n_asdu != no) {
        return SV_ERR_COUNT;
    }
    return SV_OK;
}

int sv_decode_92le_fast(const uint8_t *buf, size_t len, uint16_t *appid, uint16_t *smpcnt,
                        int32_t value[SV_NVALUES], uint32_t quality[SV_NVALUES])
{
    eth61850_hdr h;
    size_t off, alen;
    int rc = eth61850_get_hdr(buf, len, SV_ETHERTYPE, &h, &off, &alen);
    if (rc < 0) {
        return rc;
    }
    ber_reader r = { buf, off, off + alen };
    uint8_t tag;
    size_t vp, vl;
    if (ber_r_tlv(&r, &tag, &vp, &vl) < 0 || tag != 0x60) {
        return SV_ERR_BER;
    }
    ber_reader pdu = { buf, vp, vp + vl };
    if (ber_r_tlv(&pdu, &tag, &vp, &vl) < 0 || tag != 0x80 || vl != 1 || buf[vp] != 1) {
        return SV_ERR_COUNT;
    }
    if (ber_r_tlv(&pdu, &tag, &vp, &vl) < 0 || tag != 0xA2) {
        return SV_ERR_TAG;
    }
    ber_reader seq = { buf, vp, vp + vl };
    if (ber_r_tlv(&seq, &tag, &vp, &vl) < 0 || tag != 0x30) {
        return SV_ERR_TAG;
    }
    ber_reader asdu = { buf, vp, vp + vl };
    bool have_cnt = false, have_data = false;
    while (asdu.pos < asdu.end) {
        if (ber_r_tlv(&asdu, &tag, &vp, &vl) < 0) {
            return SV_ERR_BER;
        }
        if (tag == 0x82) {
            if (vl != 2) {
                return SV_ERR_FIELD;
            }
            *smpcnt = get_be16(buf + vp);
            have_cnt = true;
        } else if (tag == 0x87) {
            if (vl != SV_SEQDATA_92LE) {
                return SV_ERR_FIELD;
            }
            for (int i = 0; i < SV_NVALUES; i++) {
                value[i] = (int32_t)get_be32(buf + vp + 8 * i);
                quality[i] = get_be32(buf + vp + 8 * i + 4);
            }
            have_data = true;
        }
    }
    if (!have_cnt || !have_data) {
        return SV_ERR_FIELD;
    }
    *appid = h.appid;
    return SV_OK;
}
