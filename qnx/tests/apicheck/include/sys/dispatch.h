/* Declarations for the syntax check only (unverified: docs pages not reachable;
 * written from usage in working QNX 8.0 code). */
#ifndef APICHECK_SYS_DISPATCH_H
#define APICHECK_SYS_DISPATCH_H
#include <sys/neutrino.h>
#include <sys/iomsg.h>

typedef struct _dispatch dispatch_t;

typedef struct _resmgr_context {
    rcvid_t rcvid;
    struct _msg_info info;
    void *msg;
    dispatch_t *dpp;
    int id;
    unsigned msg_max_size;
    long status;
    size_t offset;
    size_t size;
    iov_t iov[1];
} resmgr_context_t;

typedef struct _message_context {
    rcvid_t rcvid;
    struct _msg_info info;
    void *msg;
    dispatch_t *dpp;
    int id;
} message_context_t;

typedef union _dispatch_context {
    resmgr_context_t resmgr_context;
    message_context_t message_context;
} dispatch_context_t;

#define DISPATCH_FLAG_NOLOCK 0x00000001
#define MSG_FLAG_ALLOC_PULSE 0x00000100
#define MSG_FLAG_SIDE_CHANNEL 0x00000400
dispatch_t *dispatch_create(void);
dispatch_t *dispatch_create_channel(int chid, unsigned flags);
dispatch_context_t *dispatch_context_alloc(dispatch_t *dpp);
dispatch_context_t *dispatch_block(dispatch_context_t *ctp);
int dispatch_handler(dispatch_context_t *ctp);
int pulse_attach(dispatch_t *dpp, int flags, int code,
                 int (*func)(message_context_t *ctp, int code, unsigned flags, void *handle), void *handle);
int message_connect(dispatch_t *dpp, int flags);
typedef struct _name_attach {
    dispatch_t *dpp;
    int chid;
    int mntid;
    int zero[2];
} name_attach_t;

#define NAME_FLAG_ATTACH_GLOBAL 0x00000002
name_attach_t *name_attach(dispatch_t *dpp, const char *path, unsigned flags);
int name_detach(name_attach_t *attach, unsigned flags);
int name_open(const char *name, int flags);
int name_close(int coid);

#endif
