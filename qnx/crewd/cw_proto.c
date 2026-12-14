#include "cw_proto.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bkr.h"
#include "ipc.h"

/* ---------------- SHA-1 (FIPS 180-4) ---------------- */

static uint32_t rol(uint32_t x, int n)
{
    return (x << n) | (x >> (32 - n));
}

static void sha1_block(uint32_t h[5], const uint8_t *p)
{
    uint32_t w[80];
    for (int i = 0; i < 16; i++)
        w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 80; i++)
        w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; i++) {
        uint32_t f, k;
        if (i < 20) {
            f = (b & c) | (~b & d);
            k = 0x5A827999u;
        } else if (i < 40) {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1u;
        } else if (i < 60) {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDCu;
        } else {
            f = b ^ c ^ d;
            k = 0xCA62C1D6u;
        }
        uint32_t t = rol(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = rol(b, 30);
        b = a;
        a = t;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
}

void cw_sha1(const void *data, size_t n, uint8_t out[20])
{
    uint32_t h[5] = { 0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u };
    const uint8_t *p = data;
    size_t left = n;
    while (left >= 64) {
        sha1_block(h, p);
        p += 64;
        left -= 64;
    }
    uint8_t last[128];
    memset(last, 0, sizeof last);
    memcpy(last, p, left);
    last[left] = 0x80;
    size_t blocks = left + 9 > 64 ? 2 : 1;
    uint64_t bits = (uint64_t)n * 8u;
    for (int i = 0; i < 8; i++)
        last[blocks * 64 - 1 - (size_t)i] = (uint8_t)(bits >> (8 * i));
    for (size_t b = 0; b < blocks; b++)
        sha1_block(h, last + 64 * b);
    for (int i = 0; i < 5; i++) {
        out[4 * i] = (uint8_t)(h[i] >> 24);
        out[4 * i + 1] = (uint8_t)(h[i] >> 16);
        out[4 * i + 2] = (uint8_t)(h[i] >> 8);
        out[4 * i + 3] = (uint8_t)h[i];
    }
}

size_t cw_base64(const uint8_t *in, size_t n, char *out)
{
    static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16;
        if (i + 1 < n)
            v |= (uint32_t)in[i + 1] << 8;
        if (i + 2 < n)
            v |= in[i + 2];
        out[o++] = T[(v >> 18) & 63];
        out[o++] = T[(v >> 12) & 63];
        out[o++] = i + 1 < n ? T[(v >> 6) & 63] : '=';
        out[o++] = i + 2 < n ? T[v & 63] : '=';
    }
    out[o] = '\0';
    return o;
}

void cw_ws_accept(const char *key, char out[29])
{
    static const char GUID[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    char buf[128];
    size_t k = strlen(key);
    if (k > sizeof buf - sizeof GUID)
        k = sizeof buf - sizeof GUID;
    memcpy(buf, key, k);
    memcpy(buf + k, GUID, sizeof GUID - 1);
    uint8_t d[20];
    cw_sha1(buf, k + sizeof GUID - 1, d);
    cw_base64(d, 20, out);
}

/* ---------------- WebSocket frames ---------------- */

size_t cw_ws_header(uint8_t hdr[10], int opcode, size_t len)
{
    hdr[0] = (uint8_t)(0x80u | ((unsigned)opcode & 0x0Fu));
    if (len < 126) {
        hdr[1] = (uint8_t)len;
        return 2;
    }
    if (len <= 0xFFFFu) {
        hdr[1] = 126;
        hdr[2] = (uint8_t)(len >> 8);
        hdr[3] = (uint8_t)len;
        return 4;
    }
    hdr[1] = 127;
    for (int i = 0; i < 8; i++)
        hdr[2 + i] = (uint8_t)((uint64_t)len >> (56 - 8 * i));
    return 10;
}

long cw_ws_parse(uint8_t *buf, size_t n, size_t max_payload, cw_frame *f)
{
    if (n < 2)
        return 0;
    if (buf[0] & 0x70u)
        return -1;                      /* reserved bits: no extensions were agreed */
    f->fin = (buf[0] & 0x80u) != 0;
    f->opcode = buf[0] & 0x0F;
    if (!(buf[1] & 0x80u))
        return -1;                      /* client frames must be masked */
    uint64_t len = buf[1] & 0x7Fu;
    size_t pos = 2;
    if (len == 126) {
        if (n < 4)
            return 0;
        len = (uint64_t)buf[2] << 8 | buf[3];
        pos = 4;
    } else if (len == 127) {
        if (n < 10)
            return 0;
        len = 0;
        for (int i = 0; i < 8; i++)
            len = len << 8 | buf[2 + i];
        pos = 10;
    }
    if (f->opcode >= 8 && (len > 125 || !f->fin))
        return -1;
    if (len > max_payload)
        return -1;
    if (n < pos + 4 + len)
        return 0;
    const uint8_t *mask = buf + pos;
    pos += 4;
    for (size_t i = 0; i < len; i++)
        buf[pos + i] ^= mask[i & 3];
    f->payload = buf + pos;
    f->len = (size_t)len;
    return (long)(pos + len);
}

/* ---------------- paths ---------------- */

bool cw_path_ok(const char *path)
{
    size_t n = strlen(path);
    if (n == 0 || n > 200 || path[0] != '/')
        return false;
    for (size_t i = 0; i < n; i++) {
        char c = path[i];
        if (!(isalnum((unsigned char)c) || c == '.' || c == '_' || c == '-' || c == '/'))
            return false;
        if (c == '/' && (path[i + 1] == '/' || path[i + 1] == '.'))
            return false;               /* no empty or hidden component, no ".." */
    }
    return strstr(path, "..") == NULL;
}

const char *cw_mime(const char *path)
{
    static const struct { const char *ext, *type; } M[] = {
        { ".html", "text/html; charset=utf-8" }, { ".js", "text/javascript; charset=utf-8" },
        { ".css", "text/css; charset=utf-8" }, { ".json", "application/json" },
        { ".svg", "image/svg+xml" }, { ".png", "image/png" }, { ".ico", "image/x-icon" },
        { ".woff2", "font/woff2" }, { ".md", "text/markdown; charset=utf-8" }, { ".txt", "text/plain; charset=utf-8" },
        { ".csv", "text/csv; charset=utf-8" }, { ".cfg", "text/plain; charset=utf-8" },
        { ".dat", "text/plain; charset=utf-8" }, { ".jsonl", "application/x-ndjson" },
    };
    const char *dot = strrchr(path, '.');
    const char *slash = strrchr(path, '/');
    if (dot && (!slash || dot > slash))
        for (size_t i = 0; i < sizeof M / sizeof M[0]; i++)
            if (!strcmp(dot, M[i].ext))
                return M[i].type;
    return "application/octet-stream";
}

/* ---------------- HMI messages ---------------- */

static const char *find_key(const char *js, const char *key)
{
    char pat[40];
    if ((size_t)snprintf(pat, sizeof pat, "\"%s\"", key) >= sizeof pat)
        return NULL;
    const char *p = strstr(js, pat);
    if (!p)
        return NULL;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p != ':')
        return NULL;
    p++;
    while (*p == ' ' || *p == '\t')
        p++;
    return p;
}

bool cw_json_str(const char *js, const char *key, char *out, size_t cap)
{
    const char *p = find_key(js, key);
    if (!p || *p != '"')
        return false;
    p++;
    size_t n = 0;
    while (*p && *p != '"') {
        if (*p == '\\' || (unsigned char)*p < 0x20 || n + 1 >= cap)
            return false;               /* the HMI sends plain values only */
        out[n++] = *p++;
    }
    if (*p != '"')
        return false;
    out[n] = '\0';
    return true;
}

bool cw_json_int(const char *js, const char *key, long *out)
{
    const char *p = find_key(js, key);
    if (!p)
        return false;
    char *end;
    long v = strtol(p, &end, 10);
    if (end == p || (*end != ',' && *end != '}' && *end != ' '))
        return false;
    *out = v;
    return true;
}

const char *cw_refusal_name(int rc)
{
    switch (rc) {
    case 0: return "accepted";
    case MIDAIR_REFUSE_ROLE: return "role";
    case MIDAIR_REFUSE_STATE: return "state";
    case MIDAIR_REFUSE_TOKENS: return "tokens";
    case MIDAIR_REFUSE_LINECHECK: return "linecheck";
    case MIDAIR_REFUSE_BLIND: return "blind";
    case MIDAIR_REFUSE_FEEDER: return "feeder";
    case MIDAIR_REFUSE_STORAGE: return "storage";
    case MIDAIR_REFUSE_BAD: return "bad";
    case MIDAIR_REFUSE_PIN: return "pin";
    case MIDAIR_REFUSE_BREAKER: return "breaker";
    case IPC_ERR_LINK: return "no_lockoutd";
    default: return "other";
    }
}

const char *cw_refusal_words(int rc, unsigned state_after)
{
    if (rc == MIDAIR_REFUSE_LINECHECK && state_after == BKR_ST_CLOSE_PENDING_TEST)
        return "Two crew agree. The line check is running now: the feeder closes only if the far end sees every phase.";
    switch (rc) {
    case 0: return "Closed. Both crew confirmed and the line check passed.";
    case MIDAIR_REFUSE_ROLE: return "Refused: this station may not send that command.";
    case MIDAIR_REFUSE_STATE: return "Refused: the feeder is not tripped or locked, so there is nothing to close.";
    case MIDAIR_REFUSE_TOKENS: return "Recorded. A second, different crew member must confirm within 60 seconds.";
    case MIDAIR_REFUSE_LINECHECK: return "Refused: the line check has not passed in the last 10 seconds. The far end does "
                                         "not see every phase, so the wire may still be down.";
    case MIDAIR_REFUSE_BLIND: return "Refused: the feeder's relay is blind (its process is not running). Closing "
                                     "without protection is not allowed.";
    case MIDAIR_REFUSE_FEEDER: return "Refused: no such feeder.";
    case MIDAIR_REFUSE_STORAGE: return "Refused: the lock file could not be written, so nothing was changed.";
    case MIDAIR_REFUSE_BAD: return "Refused: the request was malformed.";
    case MIDAIR_REFUSE_PIN: return "Refused: the PIN does not match this crew number.";
    case MIDAIR_REFUSE_BREAKER: return "Refused: the breaker is not answering or reports itself unhealthy.";
    case IPC_ERR_LINK: return "Refused: the lockout process is not reachable. The feeder stays as it is.";
    default: return "Refused.";
    }
}
