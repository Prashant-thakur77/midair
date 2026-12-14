/* Raw Ethernet transmit for GOOSE (QNX: /dev/bpf write; host: AF_PACKET). */
#ifndef MIDAIR_ETHIO_H
#define MIDAIR_ETHIO_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    int fd;
    int ifindex;
    uint8_t mac[6];
} ethio;

/* Open ifname for sending. Returns 0 or -1. */
int ethio_open(ethio *e, const char *ifname);
/* Send one frame (padded to 60 bytes). Returns 0 or -1. */
int ethio_send(ethio *e, const uint8_t *frame, size_t len);
void ethio_close(ethio *e);

#endif
