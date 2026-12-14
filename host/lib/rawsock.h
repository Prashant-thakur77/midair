/* Raw Ethernet on the Linux host (AF_PACKET). Used by svpub and the host tools. */
#ifndef MIDAIR_RAWSOCK_H
#define MIDAIR_RAWSOCK_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    int fd;
    int ifindex;
    uint8_t mac[6];
} rawsock;

/* Open a raw socket bound to ifname receiving all ethertypes (promiscuous if promisc). */
int rawsock_open(rawsock *s, const char *ifname, int promisc);
/* Receive only frames that arrive on the interface, not copies of frames sent from this host on it
 * (the station's own SV, or a flood another tool sends out of the same port). 0 on success. */
int rawsock_ignore_outgoing(rawsock *s);
int rawsock_send(rawsock *s, const uint8_t *frame, size_t len);
/* Receive one frame; timeout_ms < 0 blocks. Returns length, 0 on timeout or on a
 * looped-back frame we sent, -1 on error. */
int rawsock_recv(rawsock *s, uint8_t *buf, size_t cap, int timeout_ms);
void rawsock_close(rawsock *s);

#endif
