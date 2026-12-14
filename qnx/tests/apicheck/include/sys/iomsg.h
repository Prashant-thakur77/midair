/* Declarations for the syntax check only (unverified). */
#ifndef APICHECK_SYS_IOMSG_H
#define APICHECK_SYS_IOMSG_H
#include <stdint.h>
#define _IO_BASE 0x100
#define _IO_CONNECT (_IO_BASE + 0)
#define _IO_MAX (_IO_BASE + 0xFF)
struct _io_connect {
    uint16_t type;
    uint16_t subtype;
    uint32_t file_type;
    uint16_t reply_max;
    uint16_t entry_max;
    uint32_t key;
    uint32_t handle;
    uint32_t ioflag;
    uint32_t mode;
    uint16_t sflag;
    uint16_t access;
    uint16_t zero;
    uint16_t path_len;
    uint8_t eflag;
    uint8_t extra_type;
    uint16_t extra_len;
    char path[1];
};
#endif
