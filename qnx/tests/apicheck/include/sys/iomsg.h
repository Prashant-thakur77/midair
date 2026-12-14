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

/* resource-manager I/O messages (unverified layout) */
struct _io_devctl {
    uint16_t type;
    uint16_t combine_len;
    int32_t dcmd;
    uint32_t nbytes;
    int32_t zero;
};
struct _io_devctl_reply {
    uint32_t zero;
    int32_t ret_val;
    uint32_t nbytes;
    int32_t zero2;
};
typedef union {
    struct _io_devctl i;
    struct _io_devctl_reply o;
} io_devctl_t;
#define _DEVCTL_DATA(msg) ((void *)(sizeof(msg) + (char *)(&(msg))))
typedef union { struct _io_connect connect; } io_open_t;
typedef union { struct { uint16_t type; uint16_t combine_len; uint32_t nbytes; uint32_t xtype; uint32_t zero; } i; } io_read_t;
typedef union { struct { uint16_t type; uint16_t combine_len; uint32_t nbytes; uint32_t xtype; uint32_t zero; } i; } io_write_t;
typedef struct { uint16_t type; uint16_t subtype; int8_t code; uint8_t zero[3]; int32_t value; int32_t scoid; } io_pulse_t;
#endif
