/* Raw Ethernet transmit. See ethio.h. */
#include "ethio.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#if defined(__QNX__)
#include <ifaddrs.h>
#include <net/bpf.h>
#include <net/if.h>
#include <net/if_dl.h>
#include <sys/socket.h>

int ethio_open(ethio *e, const char *ifname)
{
    memset(e, 0, sizeof *e);
    e->fd = open("/dev/bpf", O_RDWR);
    if (e->fd < 0)
        return -1;
    struct ifreq ifr;
    memset(&ifr, 0, sizeof ifr);
    snprintf(ifr.ifr_name, sizeof ifr.ifr_name, "%s", ifname);
    unsigned one = 1;
    if (ioctl(e->fd, BIOCSETIF, &ifr) < 0 || ioctl(e->fd, BIOCSHDRCMPLT, &one) < 0) {
        close(e->fd);
        e->fd = -1;
        return -1;
    }
    struct ifaddrs *all = NULL;
    if (getifaddrs(&all) == 0) {
        for (struct ifaddrs *a = all; a; a = a->ifa_next)
            if (a->ifa_addr && a->ifa_addr->sa_family == AF_LINK && strcmp(a->ifa_name, ifname) == 0) {
                const struct sockaddr_dl *dl = (const struct sockaddr_dl *)a->ifa_addr;
                if (dl->sdl_alen == 6)
                    memcpy(e->mac, LLADDR(dl), 6);
            }
        freeifaddrs(all);
    }
    return 0;
}

int ethio_send(ethio *e, const uint8_t *frame, size_t len)
{
    uint8_t buf[1518];
    if (len > sizeof buf)
        return -1;
    memcpy(buf, frame, len);
    if (len < 60) {
        memset(buf + len, 0, 60 - len);
        len = 60;
    }
    return write(e->fd, buf, len) == (ssize_t)len ? 0 : -1;
}

#else
#include <arpa/inet.h>
#include <linux/if_packet.h>
#include <net/ethernet.h>
#include <net/if.h>
#include <sys/socket.h>

int ethio_open(ethio *e, const char *ifname)
{
    memset(e, 0, sizeof *e);
    e->fd = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if (e->fd < 0)
        return -1;
    struct ifreq ifr;
    memset(&ifr, 0, sizeof ifr);
    snprintf(ifr.ifr_name, sizeof ifr.ifr_name, "%s", ifname);
    if (ioctl(e->fd, SIOCGIFINDEX, &ifr) < 0) {
        close(e->fd);
        e->fd = -1;
        return -1;
    }
    e->ifindex = ifr.ifr_ifindex;
    if (ioctl(e->fd, SIOCGIFHWADDR, &ifr) == 0)
        memcpy(e->mac, ifr.ifr_hwaddr.sa_data, 6);
    return 0;
}

int ethio_send(ethio *e, const uint8_t *frame, size_t len)
{
    uint8_t buf[1518];
    if (len > sizeof buf)
        return -1;
    memcpy(buf, frame, len);
    if (len < 60) {
        memset(buf + len, 0, 60 - len);
        len = 60;
    }
    struct sockaddr_ll a;
    memset(&a, 0, sizeof a);
    a.sll_family = AF_PACKET;
    a.sll_ifindex = e->ifindex;
    a.sll_halen = 6;
    memcpy(a.sll_addr, buf, 6);
    return sendto(e->fd, buf, len, 0, (struct sockaddr *)&a, sizeof a) == (ssize_t)len ? 0 : -1;
}
#endif

void ethio_close(ethio *e)
{
    if (e->fd >= 0)
        close(e->fd);
    e->fd = -1;
}
