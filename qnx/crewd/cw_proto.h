/* crewd protocol helpers: SHA-1 and base64 for the WebSocket handshake,
 * WebSocket frames (RFC 6455), request paths, content types, and the small
 * JSON messages the HMI sends. No heap; every function works on caller
 * buffers so the selftest can check each one. */
#ifndef MIDAIR_CW_PROTO_H
#define MIDAIR_CW_PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void cw_sha1(const void *data, size_t n, uint8_t out[20]);
/* base64 of n bytes into out (needs 4*ceil(n/3)+1 bytes); returns the length. */
size_t cw_base64(const uint8_t *in, size_t n, char *out);
/* Sec-WebSocket-Accept for a Sec-WebSocket-Key (out: 29 bytes). */
void cw_ws_accept(const char *key, char out[29]);

/* Server-to-client frame header for a payload of len bytes (FIN set, not
 * masked). Returns the header length (2, 4 or 10). */
size_t cw_ws_header(uint8_t hdr[10], int opcode, size_t len);

typedef struct {
    int opcode;             /* 1 text, 2 binary, 8 close, 9 ping, 10 pong */
    bool fin;
    uint8_t *payload;       /* inside the caller's buffer, unmasked in place */
    size_t len;
} cw_frame;

/* Parse one client frame at buf. Returns the bytes it used, 0 if more bytes
 * are needed, or -1 if the frame is not allowed (not masked, too long,
 * reserved bits, fragmented control frame). */
long cw_ws_parse(uint8_t *buf, size_t n, size_t max_payload, cw_frame *f);

/* A request path that may be served: starts with '/', only [A-Za-z0-9._/-],
 * no "..", no "//", no hidden component, at most 200 bytes. */
bool cw_path_ok(const char *path);
const char *cw_mime(const char *path);

/* Fields of a flat JSON object sent by the HMI: a string value (true if
 * found and it fits) and an integer value. */
bool cw_json_str(const char *js, const char *key, char *out, size_t cap);
bool cw_json_int(const char *js, const char *key, long *out);

/* Words the HMI shows for a lockoutd reply code and the lock state after it. */
const char *cw_refusal_words(int rc, unsigned state_after);
const char *cw_refusal_name(int rc);

#endif
