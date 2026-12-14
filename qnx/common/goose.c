#include "goose.h"

#include <string.h>

#include "ber.h"

void goose_mac(uint8_t low, uint8_t mac[6])
{
    static const uint8_t base[6] = { 0x01, 0x0C, 0xCD, 0x01, 0x00, 0x00 };
    memcpy(mac, base, 6);
    mac[5] = low;
}

void goose_utc_from_ns(uint64_t ns, uint8_t t[8])
{
    uint64_t sec = ns / 1000000000ull;
    uint64_t rem = ns % 1000000000ull;
    uint32_t frac = (uint32_t)((rem << 24) / 1000000000ull);
    t[0] = (uint8_t)(sec >> 24);
    t[1] = (uint8_t)(sec >> 16);
    t[2] = (uint8_t)(sec >> 8);
    t[3] = (uint8_t)sec;
    t[4] = (uint8_t)(frac >> 16);
    t[5] = (uint8_t)(frac >> 8);
    t[6] = (uint8_t)frac;
    t[7] = 0x0A;
}

uint64_t goose_utc_to_ns(const uint8_t t[8])
{
    uint64_t sec = ((uint64_t)t[0] << 24) | ((uint64_t)t[1] << 16) | ((uint64_t)t[2] << 8) | t[3];
    uint64_t frac = ((uint64_t)t[4] << 16) | ((uint64_t)t[5] << 8) | t[6];
    return sec * 1000000000ull + ((frac * 1000000000ull) >> 24);
}

static size_t tlv_size(size_t vlen)
{
    return 1 + ber_len_size(vlen) + vlen;
}

static size_t data_value_len(const goose_data *d)
{
    switch (d->type) {
    case GD_BOOL:
        return 1;
    case GD_BITS:
        return 1 + (size_t)((d->nbits + 7) / 8);
    case GD_INT:
        return ber_int_size(d->v.i);
    case GD_UINT:
        return ber_uint_size(d->v.u);
    case GD_RAW:
        return d->v.raw.len;
    }
    return 0;
}

static void write_data(ber_writer *w, const goose_data *d)
{
    switch (d->type) {
    case GD_BOOL:
        ber_w_bool(w, 0x83, d->v.b);
        break;
    case GD_BITS: {
        size_t nbytes = (size_t)((d->nbits + 7) / 8);
        ber_w_tl(w, 0x84, 1 + nbytes);
        ber_w_byte(w, (uint8_t)(nbytes * 8 - d->nbits)); /* unused bits */
        for (size_t i = 0; i < nbytes; i++) {
            uint8_t byte = 0;
            for (size_t b = 0; b < 8; b++) {
                size_t bit = i * 8 + b;
                if (bit < d->nbits && (d->v.bits >> bit) & 1u) {
                    byte |= (uint8_t)(0x80u >> b);
                }
            }
            ber_w_byte(w, byte);
        }
        break;
    }
    case GD_INT:
        ber_w_int(w, 0x85, d->v.i);
        break;
    case GD_UINT:
        ber_w_uint(w, 0x86, d->v.u);
        break;
    case GD_RAW:
        ber_w_tl(w, d->v.raw.tag, d->v.raw.len);
        ber_w_bytes(w, d->v.raw.bytes, d->v.raw.len);
        break;
    }
}

int goose_encode(const goose_frame *f, uint8_t *buf, size_t cap)
{
    if (f->n_data > GOOSE_MAX_DATA) {
        return GOOSE_ERR_COUNT;
    }
    for (int i = 0; i < f->n_data; i++) {
        if (f->data[i].type == GD_BITS && (f->data[i].nbits < 1 || f->data[i].nbits > 32)) {
            return GOOSE_ERR_FIELD;
        }
        if (f->data[i].type == GD_RAW && (f->data[i].v.raw.len > GOOSE_RAW_MAX || (f->data[i].v.raw.tag & 0x20))) {
            return GOOSE_ERR_FIELD;
        }
    }
    int h = eth61850_put_hdr(buf, cap, &f->hdr, GOOSE_ETHERTYPE);
    if (h < 0) {
        return GOOSE_ERR_SPACE;
    }
    size_t lr = strnlen(f->gocbref, GOOSE_STR_MAX);
    size_t ld = strnlen(f->datset, GOOSE_STR_MAX);
    size_t lg = strnlen(f->goid, GOOSE_STR_MAX);
    size_t all = 0;
    for (int i = 0; i < f->n_data; i++) {
        all += tlv_size(data_value_len(&f->data[i]));
    }
    size_t body = tlv_size(lr) + tlv_size(ber_uint_size(f->tal_ms)) + tlv_size(ld) + tlv_size(lg) +
                  tlv_size(8) + tlv_size(ber_uint_size(f->stnum)) + tlv_size(ber_uint_size(f->sqnum)) +
                  tlv_size(1) + tlv_size(ber_uint_size(f->confrev)) + tlv_size(1) +
                  tlv_size(ber_uint_size(f->n_data)) + tlv_size(all);

    ber_writer w;
    ber_w_init(&w, buf + h, cap - (size_t)h);
    ber_w_tl(&w, 0x61, body);
    ber_w_str(&w, 0x80, f->gocbref, lr);
    ber_w_uint(&w, 0x81, f->tal_ms);
    ber_w_str(&w, 0x82, f->datset, ld);
    ber_w_str(&w, 0x83, f->goid, lg);
    ber_w_tl(&w, 0x84, 8);
    ber_w_bytes(&w, f->t, 8);
    ber_w_uint(&w, 0x85, f->stnum);
    ber_w_uint(&w, 0x86, f->sqnum);
    ber_w_bool(&w, 0x87, f->test);
    ber_w_uint(&w, 0x88, f->confrev);
    ber_w_bool(&w, 0x89, f->ndscom);
    ber_w_uint(&w, 0x8A, f->n_data);
    ber_w_tl(&w, 0xAB, all);
    for (int i = 0; i < f->n_data; i++) {
        write_data(&w, &f->data[i]);
    }
    if (w.overflow) {
        return GOOSE_ERR_SPACE;
    }
    eth61850_set_len(buf, &f->hdr, w.pos);
    return h + (int)w.pos;
}

static int read_str(const uint8_t *buf, size_t vp, size_t vl, char *out)
{
    if (vl > GOOSE_STR_MAX || ber_check_visible(buf + vp, vl) < 0) {
        return GOOSE_ERR_FIELD;
    }
    memcpy(out, buf + vp, vl);
    out[vl] = '\0';
    return GOOSE_OK;
}

static int read_bool(const uint8_t *buf, size_t vp, size_t vl, bool *out)
{
    if (vl != 1) {
        return GOOSE_ERR_FIELD;
    }
    *out = buf[vp] != 0;
    return GOOSE_OK;
}

static int read_data(const uint8_t *buf, size_t off, size_t len, goose_frame *f)
{
    ber_reader r = { buf, off, off + len };
    f->n_data = 0;
    while (r.pos < r.end) {
        uint8_t tag;
        size_t vp, vl;
        if (ber_r_tlv(&r, &tag, &vp, &vl) < 0) {
            return GOOSE_ERR_BER;
        }
        if (f->n_data >= GOOSE_MAX_DATA) {
            return GOOSE_ERR_COUNT;
        }
        goose_data *d = &f->data[f->n_data];
        memset(d, 0, sizeof *d);
        switch (tag) {
        case 0x83:
            d->type = GD_BOOL;
            if (read_bool(buf, vp, vl, &d->v.b) < 0) {
                return GOOSE_ERR_FIELD;
            }
            break;
        case 0x84: {
            if (vl < 2 || vl > 5) {
                return GOOSE_ERR_FIELD;
            }
            uint8_t unused = buf[vp];
            size_t nbytes = vl - 1;
            if (unused > 7) {
                return GOOSE_ERR_FIELD;
            }
            d->type = GD_BITS;
            d->nbits = (uint8_t)(nbytes * 8 - unused);
            if (d->nbits > 32 || d->nbits == 0) {
                return GOOSE_ERR_FIELD;
            }
            d->v.bits = 0;
            for (size_t bit = 0; bit < d->nbits; bit++) {
                if (buf[vp + 1 + bit / 8] & (0x80u >> (bit % 8))) {
                    d->v.bits |= 1u << bit;
                }
            }
            break;
        }
        case 0x85:
            d->type = GD_INT;
            if (ber_dec_int(buf + vp, vl, &d->v.i) < 0) {
                return GOOSE_ERR_FIELD;
            }
            break;
        case 0x86:
            d->type = GD_UINT;
            if (ber_dec_uint(buf + vp, vl, &d->v.u) < 0) {
                return GOOSE_ERR_FIELD;
            }
            break;
        default:
            /* Other primitive Data types (float, octet/visible string,
             * binary time, UTC time ...) are kept as raw bytes. Constructed
             * types (array, structure) are not used by MIDAIR and rejected. */
            if ((tag & 0x20) || vl > GOOSE_RAW_MAX) {
                return GOOSE_ERR_TAG;
            }
            d->type = GD_RAW;
            d->v.raw.tag = tag;
            d->v.raw.len = (uint8_t)vl;
            memcpy(d->v.raw.bytes, buf + vp, vl);
            break;
        }
        f->n_data++;
    }
    return GOOSE_OK;
}

int goose_decode(const uint8_t *buf, size_t len, goose_frame *f)
{
    size_t off, alen;
    int rc = eth61850_get_hdr(buf, len, GOOSE_ETHERTYPE, &f->hdr, &off, &alen);
    if (rc == SV_ERR_SHORT) {
        return GOOSE_ERR_SHORT;
    }
    if (rc == SV_ERR_ETHERTYPE) {
        return GOOSE_ERR_ETHERTYPE;
    }
    if (rc < 0) {
        return GOOSE_ERR_LENGTH;
    }
    ber_reader r = { buf, off, off + alen };
    uint8_t tag;
    size_t vp, vl;
    if (ber_r_tlv(&r, &tag, &vp, &vl) < 0) {
        return GOOSE_ERR_BER;
    }
    if (tag != 0x61) {
        return GOOSE_ERR_TAG;
    }
    ber_reader p = { buf, vp, vp + vl };
    uint32_t n_entries = 0;
    /* Fields must appear in order 0x80..0x8A, 0xAB (8-1 Annex A). */
    static const uint8_t order[] = { 0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0xAB };
    size_t next = 0;
    while (p.pos < p.end) {
        if (ber_r_tlv(&p, &tag, &vp, &vl) < 0) {
            return GOOSE_ERR_BER;
        }
        while (next < sizeof order && order[next] != tag) {
            /* goID (0x83) is optional; anything else missing is an error */
            if (order[next] != 0x83) {
                return GOOSE_ERR_FIELD;
            }
            f->goid[0] = '\0';
            next++;
        }
        if (next >= sizeof order) {
            return GOOSE_ERR_TAG;
        }
        next++;
        switch (tag) {
        case 0x80: rc = read_str(buf, vp, vl, f->gocbref); break;
        case 0x81: rc = ber_dec_uint(buf + vp, vl, &f->tal_ms) < 0 ? GOOSE_ERR_FIELD : GOOSE_OK; break;
        case 0x82: rc = read_str(buf, vp, vl, f->datset); break;
        case 0x83: rc = read_str(buf, vp, vl, f->goid); break;
        case 0x84:
            if (vl != 8) {
                return GOOSE_ERR_FIELD;
            }
            memcpy(f->t, buf + vp, 8);
            rc = GOOSE_OK;
            break;
        case 0x85: rc = ber_dec_uint(buf + vp, vl, &f->stnum) < 0 ? GOOSE_ERR_FIELD : GOOSE_OK; break;
        case 0x86: rc = ber_dec_uint(buf + vp, vl, &f->sqnum) < 0 ? GOOSE_ERR_FIELD : GOOSE_OK; break;
        case 0x87: rc = read_bool(buf, vp, vl, &f->test); break;
        case 0x88: rc = ber_dec_uint(buf + vp, vl, &f->confrev) < 0 ? GOOSE_ERR_FIELD : GOOSE_OK; break;
        case 0x89: rc = read_bool(buf, vp, vl, &f->ndscom); break;
        case 0x8A: rc = ber_dec_uint(buf + vp, vl, &n_entries) < 0 ? GOOSE_ERR_FIELD : GOOSE_OK; break;
        case 0xAB: rc = read_data(buf, vp, vl, f); break;
        default: rc = GOOSE_ERR_TAG; break;
        }
        if (rc < 0) {
            return rc;
        }
    }
    if (next != sizeof order) {
        return GOOSE_ERR_FIELD;
    }
    if (n_entries != f->n_data) {
        return GOOSE_ERR_COUNT;
    }
    return GOOSE_OK;
}

/* ---- datasets ---- */

static void put_bits(goose_data *d, uint32_t bits, uint8_t nbits)
{
    d->type = GD_BITS;
    d->nbits = nbits;
    d->v.bits = bits;
}

void ds_trip_put(goose_frame *f, const ds_trip *d)
{
    f->n_data = 2;
    put_bits(&f->data[0], d->trip, MIDAIR_FEEDERS);
    put_bits(&f->data[1], d->close_permit, MIDAIR_FEEDERS);
}

int ds_trip_get(const goose_frame *f, ds_trip *d)
{
    if (f->n_data != 2 || f->data[0].type != GD_BITS || f->data[1].type != GD_BITS ||
        f->data[0].nbits != MIDAIR_FEEDERS || f->data[1].nbits != MIDAIR_FEEDERS) {
        return GOOSE_ERR_DATASET;
    }
    d->trip = (uint8_t)f->data[0].v.bits;
    d->close_permit = (uint8_t)f->data[1].v.bits;
    return GOOSE_OK;
}

void ds_bkr_put(goose_frame *f, const ds_bkr *d)
{
    f->n_data = 2;
    put_bits(&f->data[0], d->closed, MIDAIR_FEEDERS);
    f->data[1].type = GD_BOOL;
    f->data[1].nbits = 0;
    f->data[1].v.b = d->healthy;
}

int ds_bkr_get(const goose_frame *f, ds_bkr *d)
{
    if (f->n_data != 2 || f->data[0].type != GD_BITS || f->data[0].nbits != MIDAIR_FEEDERS ||
        f->data[1].type != GD_BOOL) {
        return GOOSE_ERR_DATASET;
    }
    d->closed = (uint8_t)f->data[0].v.bits;
    d->healthy = f->data[1].v.b;
    return GOOSE_OK;
}

void ds_vpres_put(goose_frame *f, const ds_vpres *d)
{
    f->n_data = 6;
    for (int i = 0; i < 3; i++) {
        f->data[i].type = GD_BOOL;
        f->data[i].nbits = 0;
        f->data[i].v.b = (d->present >> i) & 1u;
        f->data[3 + i].type = GD_INT;
        f->data[3 + i].nbits = 0;
        f->data[3 + i].v.i = d->rms_mv[i];
    }
}

int ds_vpres_get(const goose_frame *f, ds_vpres *d)
{
    if (f->n_data != 6) {
        return GOOSE_ERR_DATASET;
    }
    d->present = 0;
    for (int i = 0; i < 3; i++) {
        if (f->data[i].type != GD_BOOL || f->data[3 + i].type != GD_INT) {
            return GOOSE_ERR_DATASET;
        }
        if (f->data[i].v.b) {
            d->present |= (uint8_t)(1u << i);
        }
        d->rms_mv[i] = f->data[3 + i].v.i;
    }
    return GOOSE_OK;
}

void ds_probe_put(goose_frame *f, const ds_probe *d)
{
    f->n_data = 1;
    put_bits(&f->data[0], d->probe, MIDAIR_FEEDERS);
}

int ds_probe_get(const goose_frame *f, ds_probe *d)
{
    if (f->n_data != 1 || f->data[0].type != GD_BITS || f->data[0].nbits != MIDAIR_FEEDERS) {
        return GOOSE_ERR_DATASET;
    }
    d->probe = (uint8_t)f->data[0].v.bits;
    return GOOSE_OK;
}

/* ---- retransmission ---- */

void goose_retx_init(goose_retx *r, uint32_t heartbeat_ms, uint64_t now_ns)
{
    r->stnum = 1;
    r->sqnum = 0;
    r->heartbeat_ms = heartbeat_ms;
    r->interval_ms = 0;
    r->next_due_ns = now_ns;
}

void goose_retx_change(goose_retx *r, uint64_t now_ns)
{
    r->stnum++;
    if (r->stnum == 0) {
        r->stnum = 1; /* stNum 0 is reserved */
    }
    r->sqnum = 0;
    r->interval_ms = 0;
    r->next_due_ns = now_ns;
}

bool goose_retx_due(const goose_retx *r, uint64_t now_ns)
{
    return now_ns >= r->next_due_ns;
}

void goose_retx_sent(goose_retx *r, goose_frame *f, uint64_t now_ns)
{
    uint32_t next = r->interval_ms == 0 ? 2 : r->interval_ms * 2;
    if (next > r->heartbeat_ms) {
        next = r->heartbeat_ms;
    }
    f->stnum = r->stnum;
    f->sqnum = r->sqnum;
    f->tal_ms = 2 * next + 10;
    r->sqnum++;
    if (r->sqnum == 0) {
        r->sqnum = 1; /* sqNum wraps to 1 */
    }
    r->interval_ms = next;
    r->next_due_ns = now_ns + (uint64_t)next * 1000000ull;
}
