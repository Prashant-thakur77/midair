/* Declarations for the syntax check only (unverified: BSD link-level sockaddr as used with getifaddrs). */
#ifndef APICHECK_NET_IF_DL_H
#define APICHECK_NET_IF_DL_H
#include <sys/socket.h>
#include <sys/types.h>
#ifndef AF_LINK
#define AF_LINK 18
#endif
struct sockaddr_dl {
    unsigned char sdl_len;
    unsigned char sdl_family;
    unsigned short sdl_index;
    unsigned char sdl_type;
    unsigned char sdl_nlen;
    unsigned char sdl_alen;
    unsigned char sdl_slen;
    char sdl_data[46];
};
#define LLADDR(s) ((char *)((s)->sdl_data + (s)->sdl_nlen))
#endif
