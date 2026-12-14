/* IEC 61850-9-2 sampled values, MIDAIR profile (9-2LE dataset).
 * Ethertype 0x88BA, dst 01-0C-CD-04-00-xx, APPID 0x4000 + feeder.
 * One ASDU per frame at 4,000 frames/s; the decoder accepts up to SV_MAX_ASDU. */
#ifndef MIDAIR_SV_H
#define MIDAIR_SV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SV_ETHERTYPE      0x88BAu
#define SV_APPID_BASE     0x4000u
#define SV_NVALUES        8
#define SV_SEQDATA_92LE   64
#define SV_SVID_MAX       64
#define SV_MAX_ASDU       8
#define SV_MAX_SEQDATA    256
#define SV_FRAME_MAX      1518

/* Quality bit used to mark the ground-truth slots (In, Vn) in physical mode. */
#define SV_Q_TEST         (1u << 11)
#define SV_Q_INVALID      0x3u

typedef struct {
    uint8_t dst[6];
    uint8_t src[6];
    bool vlan;
    uint16_t vlan_tci;
    uint16_t appid;
    bool simulation;               /* reserved1 bit 15 (Ed.2 simulation) */
} eth61850_hdr;

typedef struct {
    char svid[SV_SVID_MAX + 1];
    uint16_t smpcnt;
    uint32_t confrev;
    uint8_t smpsynch;
    uint16_t seqdata_len;
    uint8_t seqdata[SV_MAX_SEQDATA];
} sv_asdu;

typedef struct {
    eth61850_hdr hdr;
    uint8_t n_asdu;
    sv_asdu asdu[SV_MAX_ASDU];
} sv_frame;

enum {
    SV_OK = 0,
    SV_ERR_SHORT = -1,
    SV_ERR_ETHERTYPE = -2,
    SV_ERR_LENGTH = -3,
    SV_ERR_BER = -4,
    SV_ERR_TAG = -5,
    SV_ERR_FIELD = -6,
    SV_ERR_COUNT = -7,
    SV_ERR_SPACE = -8
};

/* Fill a 9-2LE seqData block from 8 values and 8 quality words. */
void sv_pack_92le(sv_asdu *a, const int32_t value[SV_NVALUES], const uint32_t quality[SV_NVALUES]);
/* Extract values and quality from a 9-2LE seqData block. Returns 0 or -1 if the length is not 64. */
int sv_unpack_92le(const sv_asdu *a, int32_t value[SV_NVALUES], uint32_t quality[SV_NVALUES]);

/* Encode a frame; returns the frame length or a negative SV_ERR_*. */
int sv_encode(const sv_frame *f, uint8_t *buf, size_t cap);
/* Decode a frame; returns SV_OK or a negative SV_ERR_*. Never reads outside buf[0..len). */
int sv_decode(const uint8_t *buf, size_t len, sv_frame *out);

/* Fast path for the 9-2LE single-ASDU profile used by samplerd: fills appid,
 * smpcnt and the 8 values/qualities without copying strings. Returns SV_OK or < 0. */
int sv_decode_92le_fast(const uint8_t *buf, size_t len, uint16_t *appid, uint16_t *smpcnt,
                        int32_t value[SV_NVALUES], uint32_t quality[SV_NVALUES]);

/* Ethernet + IEC 61850 header shared with GOOSE. Returns header length or < 0. */
int eth61850_put_hdr(uint8_t *buf, size_t cap, const eth61850_hdr *h, uint16_t ethertype);
/* Parse the header; on success apdu_off and apdu_len locate the APDU. */
int eth61850_get_hdr(const uint8_t *buf, size_t len, uint16_t want_ethertype, eth61850_hdr *h,
                     size_t *apdu_off, size_t *apdu_len);
/* Patch the IEC 61850 length field once the APDU length is known. */
void eth61850_set_len(uint8_t *buf, const eth61850_hdr *h, size_t apdu_len);

void sv_feeder_mac(uint8_t feeder, uint8_t mac[6]);

#endif
