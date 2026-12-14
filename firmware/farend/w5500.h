/* Minimal WIZnet W5500 driver: socket 0 in MACRAW mode, raw Ethernet frames
 * out, received frames discarded. Register map from the W5500 datasheet.
 * The SPI transfer is supplied by the caller so the driver has no SDK
 * dependency. */
#ifndef MIDAIR_W5500_H
#define MIDAIR_W5500_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    void (*select)(int on);                                        /* chip select, active when on != 0 */
    void (*xfer)(const uint8_t *tx, uint8_t *rx, size_t n);        /* full duplex; tx or rx may be NULL */
} w5500_io;

/* Common registers (block 0) */
#define W5500_MR 0x0000u
#define W5500_SHAR 0x0009u
#define W5500_PHYCFGR 0x002Eu
#define W5500_VERSIONR 0x0039u
/* Socket n registers (block 1 + 4n) */
#define W5500_Sn_MR 0x0000u
#define W5500_Sn_CR 0x0001u
#define W5500_Sn_SR 0x0003u
#define W5500_Sn_RXBUF_SIZE 0x001Eu
#define W5500_Sn_TXBUF_SIZE 0x001Fu
#define W5500_Sn_TX_FSR 0x0020u
#define W5500_Sn_TX_WR 0x0024u
#define W5500_Sn_RX_RSR 0x0026u
#define W5500_Sn_RX_RD 0x0028u
#define W5500_BLOCK_COMMON 0u
#define W5500_BLOCK_SREG(n) (1u + 4u * (n))
#define W5500_BLOCK_TX(n) (2u + 4u * (n))
#define W5500_BLOCK_RX(n) (3u + 4u * (n))
#define W5500_MR_RST 0x80u
#define W5500_Sn_MR_MACRAW 0x04u
#define W5500_Sn_MR_MFEN 0x80u          /* MACRAW: MAC filter, keeps unwanted traffic out of the RX buffer */
#define W5500_Sn_CR_OPEN 0x01u
#define W5500_Sn_CR_SEND 0x20u
#define W5500_Sn_CR_RECV 0x40u
#define W5500_SOCK_MACRAW 0x42u

/* Control byte: block select, read/write, variable-length mode. */
static inline uint8_t w5500_ctrl(unsigned block, int write)
{
    return (uint8_t)((block << 3) | (write ? 0x04u : 0x00u));
}

/* Reset, check the version, set the MAC, open socket 0 in MACRAW with all 16 KB
 * of TX and RX buffer. Returns 0, -1 (no chip) or -2 (socket did not open). */
int w5500_init(const w5500_io *io, const uint8_t mac[6], void (*delay_ms)(unsigned));
/* Queue one frame (no FCS; the W5500 adds it). 0, or -1 when the TX buffer is full. */
int w5500_send(const w5500_io *io, const uint8_t *frame, size_t len);
/* Throw away anything received. */
void w5500_drain(const w5500_io *io);
/* 1 when the PHY reports link up. */
int w5500_link(const w5500_io *io);

void w5500_write(const w5500_io *io, uint16_t addr, unsigned block, const uint8_t *p, size_t n);
void w5500_read(const w5500_io *io, uint16_t addr, unsigned block, uint8_t *p, size_t n);

#endif
