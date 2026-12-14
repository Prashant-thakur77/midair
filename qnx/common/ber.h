/* Minimal BER (ASN.1 Basic Encoding Rules) helpers for the frames MIDAIR uses.
 * Zero allocation; every read is bounds-checked against the caller's limit. */
#ifndef MIDAIR_BER_H
#define MIDAIR_BER_H

#include <stddef.h>
#include <stdint.h>

/* Writer: appends to buf[0..cap). On overflow the writer latches an error and
 * further writes are ignored, so callers check once at the end. */
typedef struct {
    uint8_t *buf;
    size_t cap;
    size_t pos;
    int overflow;
} ber_writer;

void ber_w_init(ber_writer *w, uint8_t *buf, size_t cap);
void ber_w_byte(ber_writer *w, uint8_t b);
void ber_w_bytes(ber_writer *w, const void *p, size_t n);
/* Number of bytes a BER length field takes for len (1..3; len < 65536). */
size_t ber_len_size(size_t len);
void ber_w_tl(ber_writer *w, uint8_t tag, size_t len);
/* Fixed-width big-endian unsigned value with tag (as 9-2LE smpCnt/confRev use). */
void ber_w_fixed_u(ber_writer *w, uint8_t tag, uint32_t v, size_t width);
/* Minimal two's-complement INTEGER encodings. */
size_t ber_uint_size(uint32_t v);
size_t ber_int_size(int32_t v);
void ber_w_uint(ber_writer *w, uint8_t tag, uint32_t v);
void ber_w_int(ber_writer *w, uint8_t tag, int32_t v);
void ber_w_bool(ber_writer *w, uint8_t tag, int v);
void ber_w_str(ber_writer *w, uint8_t tag, const char *s, size_t n);

/* Reader over buf[pos..end). */
typedef struct {
    const uint8_t *buf;
    size_t pos;
    size_t end;
} ber_reader;

/* Read one tag + length. On success the value is buf[*vpos .. *vpos + *vlen)
 * and the reader is advanced past the value. Returns 0 or -1. */
int ber_r_tlv(ber_reader *r, uint8_t *tag, size_t *vpos, size_t *vlen);
/* Decode helpers over an already-located value. Return 0 or -1. */
int ber_dec_uint(const uint8_t *p, size_t n, uint32_t *out);
int ber_dec_int(const uint8_t *p, size_t n, int32_t *out);
int ber_dec_fixed_u(const uint8_t *p, size_t n, uint32_t *out);
/* VisibleString: every byte printable ASCII (0x20..0x7E). Returns 0 or -1. */
int ber_check_visible(const uint8_t *p, size_t n);

#endif
