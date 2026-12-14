/* Declarations for the syntax check only (unverified: docs pages not reachable;
 * written from usage in working QNX 8.0 resource managers). */
#ifndef APICHECK_SYS_RESMGR_H
#define APICHECK_SYS_RESMGR_H
#include <sys/dispatch.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>

#ifndef RESMGR_HANDLE_T
#define RESMGR_HANDLE_T void
#endif
#ifndef RESMGR_OCB_T
#define RESMGR_OCB_T void
#endif

enum _file_type { _FTYPE_ANY = 0, _FTYPE_FILE = 1, _FTYPE_LINK = 2 };

typedef struct _resmgr_attr {
    unsigned flags;
    unsigned nparts_max;
    unsigned msg_max_size;
    int (*other_func)(resmgr_context_t *ctp, void *msg);
    unsigned reserved[4];
} resmgr_attr_t;

typedef struct _resmgr_connect_funcs {
    unsigned nfuncs;
    int (*open)(resmgr_context_t *ctp, io_open_t *msg, RESMGR_HANDLE_T *handle, void *extra);
    void *other[8];
} resmgr_connect_funcs_t;

typedef struct _resmgr_io_funcs {
    unsigned nfuncs;
    int (*read)(resmgr_context_t *ctp, io_read_t *msg, RESMGR_OCB_T *ocb);
    int (*write)(resmgr_context_t *ctp, io_write_t *msg, RESMGR_OCB_T *ocb);
    int (*close_ocb)(resmgr_context_t *ctp, void *reserved, RESMGR_OCB_T *ocb);
    int (*devctl)(resmgr_context_t *ctp, io_devctl_t *msg, RESMGR_OCB_T *ocb);
    int (*unblock)(resmgr_context_t *ctp, io_pulse_t *msg, RESMGR_OCB_T *ocb);
    void *other[24];
} resmgr_io_funcs_t;

#define _RESMGR_CONNECT_NFUNCS 9
#define _RESMGR_IO_NFUNCS 29
#define _RESMGR_DEFAULT (-1)
#define _RESMGR_NOREPLY (-2)
#define _RESMGR_NPARTS(n) (-((n) + 2))
#define _RESMGR_ERRNO(e) (e)

int resmgr_attach(dispatch_t *dpp, resmgr_attr_t *attr, const char *path, enum _file_type file_type,
                  unsigned flags, const resmgr_connect_funcs_t *connect_funcs, const resmgr_io_funcs_t *io_funcs,
                  RESMGR_HANDLE_T *handle);
ssize_t resmgr_msgget(resmgr_context_t *ctp, void *msg, size_t size, size_t offset);
#endif
