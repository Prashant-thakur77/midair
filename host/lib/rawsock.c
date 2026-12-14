#include "rawsock.h"

#include <arpa/inet.h>
#include <linux/if_packet.h>
#include <net/ethernet.h>
#include <net/if.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

int rawsock_open(rawsock *s, const char *ifname, int promisc)
{
    s->fd = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if (s->fd < 0) {
        perror("socket(AF_PACKET)");
        return -1;
    }
    struct ifreq ifr;
    memset(&ifr, 0, sizeof ifr);
    snprintf(ifr.ifr_name, sizeof ifr.ifr_name, "%s", ifname);
    if (ioctl(s->fd, SIOCGIFINDEX, &ifr) < 0) {
        perror("SIOCGIFINDEX");
        close(s->fd);
        return -1;
    }
    s->ifindex = ifr.ifr_ifindex;
    if (ioctl(s->fd, SIOCGIFHWADDR, &ifr) == 0) {
        memcpy(s->mac, ifr.ifr_hwaddr.sa_data, 6);
    }
    struct sockaddr_ll sll;
    memset(&sll, 0, sizeof sll);
    sll.sll_family = AF_PACKET;
    sll.sll_protocol = htons(ETH_P_ALL);
    sll.sll_ifindex = s->ifindex;
    if (bind(s->fd, (struct sockaddr *)&sll, sizeof sll) < 0) {
        perror("bind");
        close(s->fd);
        return -1;
    }
    if (promisc) {
        struct packet_mreq mr;
        memset(&mr, 0, sizeof mr);
        mr.mr_ifindex = s->ifindex;
        mr.mr_type = PACKET_MR_PROMISC;
        setsockopt(s->fd, SOL_PACKET, PACKET_ADD_MEMBERSHIP, &mr, sizeof mr);
    }
    int big = 4 << 20;
    setsockopt(s->fd, SOL_SOCKET, SO_RCVBUF, &big, sizeof big);
    setsockopt(s->fd, SOL_SOCKET, SO_SNDBUF, &big, sizeof big);
    return 0;
}

int rawsock_ignore_outgoing(rawsock *s)
{
#ifdef PACKET_IGNORE_OUTGOING
    int one = 1;
    return setsockopt(s->fd, SOL_PACKET, PACKET_IGNORE_OUTGOING, &one, sizeof one);
#else
    (void)s;
    return -1;
#endif
}

int rawsock_send(rawsock *s, const uint8_t *frame, size_t len)
{
    uint8_t pad[60];
    if (len < 60) {
        memset(pad, 0, sizeof pad);
        memcpy(pad, frame, len);
        frame = pad;
        len = 60;
    }
    ssize_t n = send(s->fd, frame, len, 0);
    return n == (ssize_t)len ? 0 : -1;
}

int rawsock_recv(rawsock *s, uint8_t *buf, size_t cap, int timeout_ms)
{
    struct pollfd p = { .fd = s->fd, .events = POLLIN };
    int r = poll(&p, 1, timeout_ms);
    if (r <= 0) {
        return r;
    }
    struct sockaddr_ll from;
    socklen_t fl = sizeof from;
    ssize_t n = recvfrom(s->fd, buf, cap, 0, (struct sockaddr *)&from, &fl);
    if (n < 0) {
        return -1;
    }
    if (from.sll_pkttype == PACKET_OUTGOING) {
        return 0; /* our own transmission looped back: not a received frame */
    }
    return (int)n;
}

void rawsock_close(rawsock *s)
{
    if (s->fd >= 0) {
        close(s->fd);
    }
    s->fd = -1;
}
