/* W5500 MACRAW driver. See w5500.h. */
#include "w5500.h"

void w5500_write(const w5500_io *io, uint16_t addr, unsigned block, const uint8_t *p, size_t n)
{
    uint8_t h[3] = { (uint8_t)(addr >> 8), (uint8_t)addr, w5500_ctrl(block, 1) };
    io->select(1);
    io->xfer(h, NULL, 3);
    io->xfer(p, NULL, n);
    io->select(0);
}

void w5500_read(const w5500_io *io, uint16_t addr, unsigned block, uint8_t *p, size_t n)
{
    uint8_t h[3] = { (uint8_t)(addr >> 8), (uint8_t)addr, w5500_ctrl(block, 0) };
    io->select(1);
    io->xfer(h, NULL, 3);
    io->xfer(NULL, p, n);
    io->select(0);
}

static uint8_t rd8(const w5500_io *io, uint16_t a, unsigned b)
{
    uint8_t v;
    w5500_read(io, a, b, &v, 1);
    return v;
}

static void wr8(const w5500_io *io, uint16_t a, unsigned b, uint8_t v)
{
    w5500_write(io, a, b, &v, 1);
}

/* 16-bit counters change under us: read until two reads agree (datasheet advice). */
static uint16_t rd16(const w5500_io *io, uint16_t a, unsigned b)
{
    uint16_t prev = 0, v = 0;
    for (int i = 0; i < 8; i++) {
        uint8_t x[2];
        w5500_read(io, a, b, x, 2);
        v = (uint16_t)(x[0] << 8 | x[1]);
        if (i && v == prev)
            break;
        prev = v;
    }
    return v;
}

static void wr16(const w5500_io *io, uint16_t a, unsigned b, uint16_t v)
{
    uint8_t x[2] = { (uint8_t)(v >> 8), (uint8_t)v };
    w5500_write(io, a, b, x, 2);
}

static void cmd(const w5500_io *io, uint8_t c)
{
    wr8(io, W5500_Sn_CR, W5500_BLOCK_SREG(0), c);
    for (int i = 0; i < 10000 && rd8(io, W5500_Sn_CR, W5500_BLOCK_SREG(0)); i++) {
    }
}

int w5500_init(const w5500_io *io, const uint8_t mac[6], void (*delay_ms)(unsigned))
{
    wr8(io, W5500_MR, W5500_BLOCK_COMMON, W5500_MR_RST);
    delay_ms(2);
    if (rd8(io, W5500_VERSIONR, W5500_BLOCK_COMMON) != 0x04)
        return -1;
    w5500_write(io, W5500_SHAR, W5500_BLOCK_COMMON, mac, 6);
    for (unsigned s = 0; s < 8; s++) {
        wr8(io, W5500_Sn_RXBUF_SIZE, W5500_BLOCK_SREG(s), s == 0 ? 16 : 0);
        wr8(io, W5500_Sn_TXBUF_SIZE, W5500_BLOCK_SREG(s), s == 0 ? 16 : 0);
    }
    wr8(io, W5500_Sn_MR, W5500_BLOCK_SREG(0), W5500_Sn_MR_MACRAW | W5500_Sn_MR_MFEN);
    cmd(io, W5500_Sn_CR_OPEN);
    for (int i = 0; i < 100; i++) {
        if (rd8(io, W5500_Sn_SR, W5500_BLOCK_SREG(0)) == W5500_SOCK_MACRAW)
            return 0;
        delay_ms(1);
    }
    return -2;
}

int w5500_send(const w5500_io *io, const uint8_t *frame, size_t len)
{
    if (rd16(io, W5500_Sn_TX_FSR, W5500_BLOCK_SREG(0)) < len)
        return -1;
    uint16_t wr = rd16(io, W5500_Sn_TX_WR, W5500_BLOCK_SREG(0));
    w5500_write(io, wr, W5500_BLOCK_TX(0), frame, len);   /* the buffer address wraps inside the chip */
    wr16(io, W5500_Sn_TX_WR, W5500_BLOCK_SREG(0), (uint16_t)(wr + len));
    cmd(io, W5500_Sn_CR_SEND);
    return 0;
}

void w5500_drain(const w5500_io *io)
{
    uint16_t n = rd16(io, W5500_Sn_RX_RSR, W5500_BLOCK_SREG(0));
    if (!n)
        return;
    uint16_t rd = rd16(io, W5500_Sn_RX_RD, W5500_BLOCK_SREG(0));
    wr16(io, W5500_Sn_RX_RD, W5500_BLOCK_SREG(0), (uint16_t)(rd + n));
    cmd(io, W5500_Sn_CR_RECV);
}

int w5500_link(const w5500_io *io)
{
    return rd8(io, W5500_PHYCFGR, W5500_BLOCK_COMMON) & 1u;
}
