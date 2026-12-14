#include "ber.h"

#include <string.h>

void ber_w_init(ber_writer *w, uint8_t *buf, size_t cap)
{
    w->buf = buf;
    w->cap = cap;
    w->pos = 0;
    w->overflow = 0;
}

void ber_w_byte(ber_writer *w, uint8_t b)
{
    if (w->overflow || w->pos >= w->cap) {
        w->overflow = 1;
        return;
    }
    w->buf[w->pos++] = b;
}

void ber_w_bytes(ber_writer *w, const void *p, size_t n)
{
    if (w->overflow || n > w->cap - w->pos) {
        w->overflow = 1;
        return;
    }
    if (n) {
        memcpy(w->buf + w->pos, p, n);
    }
    w->pos += n;
}

size_t ber_len_size(size_t len)
{
    if (len < 0x80) {
        return 1;
    }
    if (len <= 0xFF) {
        return 2;
    }
    return 3;
}

void ber_w_tl(ber_writer *w, uint8_t tag, size_t len)
{
    ber_w_byte(w, tag);
    if (len < 0x80) {
        ber_w_byte(w, (uint8_t)len);
    } else if (len <= 0xFF) {
        ber_w_byte(w, 0x81);
        ber_w_byte(w, (uint8_t)len);
    } else if (len <= 0xFFFF) {
        ber_w_byte(w, 0x82);
        ber_w_byte(w, (uint8_t)(len >> 8));
        ber_w_byte(w, (uint8_t)len);
    } else {
        w->overflow = 1;
    }
}

void ber_w_fixed_u(ber_writer *w, uint8_t tag, uint32_t v, size_t width)
{
    ber_w_tl(w, tag, width);
    for (size_t i = width; i > 0; i--) {
        ber_w_byte(w, (uint8_t)(v >> (8 * (i - 1))));
    }
}

size_t ber_uint_size(uint32_t v)
{
    /* Unsigned values are encoded as non-negative INTEGERs: add a leading
     * zero byte when the top bit of the first byte would be set. */
    size_t n = 1;
    while (n < 4 && (v >> (8 * n)) != 0) {
        n++;
    }
    if ((v >> (8 * n - 1)) & 1u) {
        n++;
    }
    return n;
}

size_t ber_int_size(int32_t v)
{
    size_t n = 4;
    uint32_t u = (uint32_t)v;
    while (n > 1) {
        uint32_t top9 = (u >> (8 * n - 9)) & 0x1FFu;
        if (top9 == 0 || top9 == 0x1FF) {
            n--;
        } else {
            break;
        }
    }
    return n;
}

void ber_w_uint(ber_writer *w, uint8_t tag, uint32_t v)
{
    size_t n = ber_uint_size(v);
    ber_w_tl(w, tag, n);
    for (size_t i = n; i > 0; i--) {
        size_t shift = 8 * (i - 1);
        ber_w_byte(w, shift >= 32 ? 0 : (uint8_t)(v >> shift));
    }
}

void ber_w_int(ber_writer *w, uint8_t tag, int32_t v)
{
    size_t n = ber_int_size(v);
    uint32_t u = (uint32_t)v;
    ber_w_tl(w, tag, n);
    for (size_t i = n; i > 0; i--) {
        ber_w_byte(w, (uint8_t)(u >> (8 * (i - 1))));
    }
}

void ber_w_bool(ber_writer *w, uint8_t tag, int v)
{
    ber_w_tl(w, tag, 1);
    ber_w_byte(w, v ? 0xFF : 0x00);
}

void ber_w_str(ber_writer *w, uint8_t tag, const char *s, size_t n)
{
    ber_w_tl(w, tag, n);
    ber_w_bytes(w, s, n);
}

int ber_r_tlv(ber_reader *r, uint8_t *tag, size_t *vpos, size_t *vlen)
{
    if (r->pos >= r->end || r->end - r->pos < 2) {
        return -1;
    }
    uint8_t t = r->buf[r->pos++];
    if ((t & 0x1F) == 0x1F) {
        return -1; /* multi-byte tags are never used in SV/GOOSE */
    }
    uint8_t l0 = r->buf[r->pos++];
    size_t len;
    if (l0 < 0x80) {
        len = l0;
    } else if (l0 == 0x81) {
        if (r->pos >= r->end) {
            return -1;
        }
        len = r->buf[r->pos++];
    } else if (l0 == 0x82) {
        if (r->end - r->pos < 2) {
            return -1;
        }
        len = ((size_t)r->buf[r->pos] << 8) | r->buf[r->pos + 1];
        r->pos += 2;
    } else {
        return -1; /* indefinite or oversize lengths are rejected */
    }
    if (len > r->end - r->pos) {
        return -1;
    }
    *tag = t;
    *vpos = r->pos;
    *vlen = len;
    r->pos += len;
    return 0;
}

int ber_dec_uint(const uint8_t *p, size_t n, uint32_t *out)
{
    if (n == 0 || n > 5) {
        return -1;
    }
    if (p[0] & 0x80) {
        return -1; /* negative */
    }
    if (n == 5 && p[0] != 0) {
        return -1;
    }
    uint64_t v = 0;
    for (size_t i = 0; i < n; i++) {
        v = (v << 8) | p[i];
    }
    if (v > 0xFFFFFFFFull) {
        return -1;
    }
    *out = (uint32_t)v;
    return 0;
}

int ber_dec_int(const uint8_t *p, size_t n, int32_t *out)
{
    if (n == 0 || n > 4) {
        return -1;
    }
    uint32_t v = (p[0] & 0x80) ? 0xFFFFFFFFu : 0;
    for (size_t i = 0; i < n; i++) {
        v = (v << 8) | p[i];
    }
    *out = (int32_t)v;
    return 0;
}

int ber_dec_fixed_u(const uint8_t *p, size_t n, uint32_t *out)
{
    if (n == 0 || n > 4) {
        return -1;
    }
    uint32_t v = 0;
    for (size_t i = 0; i < n; i++) {
        v = (v << 8) | p[i];
    }
    *out = v;
    return 0;
}

int ber_check_visible(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (p[i] < 0x20 || p[i] > 0x7E) {
            return -1;
        }
    }
    return 0;
}
