/* Declarations for the syntax check only (unverified: docs pages not reachable;
 * written from usage in working QNX 8.0 code). */
#ifndef APICHECK_SYS_DISPATCH_H
#define APICHECK_SYS_DISPATCH_H
#include <sys/neutrino.h>
#include <sys/iomsg.h>

typedef struct _dispatch dispatch_t;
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
