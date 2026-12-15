/* Local message passing. See ipc.h. */
#if !defined(__QNX__)
#define _GNU_SOURCE 1   /* struct ucred for SO_PEERCRED */
#endif

#include "ipc.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#if defined(__QNX__)

#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <time.h>

typedef struct {
    uint16_t type;          /* _IO_MAX + 1 and up: ours */
    uint16_t code;
    uint32_t len;
} qhdr;

#define QTYPE_REQ (_IO_MAX + 64)

struct ipc_server {
    name_attach_t *att;
};

ipc_server *ipc_server_open(const char *name)
{
    ipc_server *s = calloc(1, sizeof *s);
    if (!s)
        return NULL;
    /* name_attach creates the channel; it carries _NTO_CHF_DISCONNECT so the
     * kernel tells us when a client process goes away. */
    s->att = name_attach(NULL, name, 0);
    if (!s->att) {
        free(s);
        return NULL;
    }
    return s;
}

int ipc_server_wait(ipc_server *s, ipc_event *ev, int timeout_ms)
{
    union {
        struct _pulse pulse;
        qhdr h;
        struct _io_connect con;
        uint8_t raw[sizeof(qhdr) + IPC_MAX_MSG];
    } m;
    struct _msg_info info;
    memset(ev, 0, sizeof *ev);
    for (;;) {
        if (timeout_ms >= 0) {
            uint64_t ns = (uint64_t)timeout_ms * 1000000u;
            TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_RECEIVE, NULL, &ns, NULL);
        }
        rcvid_t rcvid = MsgReceive(s->att->chid, &m, sizeof m, &info);
        if (rcvid == -1) {
            if (errno == ETIMEDOUT) {
                ev->kind = IPC_EV_TIMEOUT;
                return 0;
            }
            ev->kind = IPC_EV_ERROR;
            return -1;
        }
        if (rcvid == 0) {
            if (m.pulse.code == _PULSE_CODE_DISCONNECT) {
                ConnectDetach(m.pulse.scoid);
                ev->kind = IPC_EV_DISCONNECT;
                ev->client = m.pulse.scoid;
                return 0;
            }
            if (m.pulse.code == _PULSE_CODE_UNBLOCK)
                continue;
            ev->kind = IPC_EV_PULSE;
            ev->client = m.pulse.scoid;
            ev->code = m.pulse.code - _PULSE_CODE_MINAVAIL;
            ev->value = m.pulse.value.sival_int;
            return 0;
        }
        if (m.h.type == _IO_CONNECT) {
            /* name_open() sends a connect message: accept it */
            MsgReply(rcvid, EOK, NULL, 0);
            struct _client_info ci;
            ev->kind = IPC_EV_CONNECT;
            ev->client = info.scoid;
            ev->pid = info.pid;
            if (ConnectClientInfo(info.scoid, &ci, 0) == 0)
                ev->uid = ci.cred.euid;
            return 0;
        }
        if (m.h.type != QTYPE_REQ || m.h.len > IPC_MAX_MSG) {
            MsgError(rcvid, ENOSYS);
            continue;
        }
        ev->kind = IPC_EV_MSG;
#ifdef MIDAIR_MONOLITH
        ev->client = info.coid;     /* one client process, so one scoid: its connections differ by coid */
#else
        ev->client = info.scoid;
#endif
        ev->rcvid = (int)rcvid;
        ev->code = m.h.code;
        ev->pid = info.pid;
        ev->len = m.h.len;
        memcpy(ev->data, m.raw + sizeof(qhdr), m.h.len);
        return 0;
    }
}

int ipc_reply(ipc_server *s, int rcvid, int32_t status, const void *data, size_t len)
{
    (void)s;
    iov_t iov[2];
    SETIOV(&iov[0], &status, sizeof status);
    SETIOV_CONST(&iov[1], data, len);
    return MsgReplyv(rcvid, EOK, iov, data && len ? 2 : 1);
}

void ipc_server_close(ipc_server *s)
{
    if (!s)
        return;
    name_detach(s->att, 0);
    free(s);
}

int ipc_connect(const char *name)
{
    return name_open(name, 0);
}

int32_t ipc_send(int coid, int code, const void *data, size_t len, void *reply, size_t rlen)
{
    if (len > IPC_MAX_MSG)
        return IPC_ERR_LINK;
    qhdr h = { QTYPE_REQ, (uint16_t)code, (uint32_t)len };
    iov_t siov[2], riov[2];
    int32_t status = IPC_ERR_LINK;
    SETIOV(&siov[0], &h, sizeof h);
    SETIOV_CONST(&siov[1], data, len);
    SETIOV(&riov[0], &status, sizeof status);
    SETIOV(&riov[1], reply, rlen);
    if (MsgSendv(coid, siov, data && len ? 2 : 1, riov, reply && rlen ? 2 : 1) == -1)
        return IPC_ERR_LINK;
    return status;
}

int ipc_pulse(int coid, int code, int32_t value)
{
    return MsgSendPulse(coid, -1, _PULSE_CODE_MINAVAIL + code, value) == -1 ? -1 : 0;
}

void ipc_close(int coid)
{
    name_close(coid);
}

#else /* host transport */

#include <poll.h>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

typedef struct {
    uint32_t kind;          /* 1 request, 2 pulse, 3 reply */
    int32_t code;           /* request/pulse code, or reply status */
    int32_t value;
    uint32_t len;
} hhdr;

struct ipc_server {
    int lfd;
    char path[108];
    struct {
        int fd;
        pid_t pid;
        uid_t uid;
    } c[IPC_MAX_CLIENTS];
    int next_id;
    int ids[IPC_MAX_CLIENTS];
};

static int run_path(const char *name, char *out, size_t n)
{
    const char *dir = getenv("MIDAIR_RUN");
    if (!dir || !*dir)
        dir = "/tmp/midair-run";
    mkdir(dir, 0700);
    int k = snprintf(out, n, "%s/%s.sock", dir, name);
    return k > 0 && (size_t)k < n ? 0 : -1;
}

ipc_server *ipc_server_open(const char *name)
{
    ipc_server *s = calloc(1, sizeof *s);
    if (!s)
        return NULL;
    struct sockaddr_un a;
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    if (run_path(name, a.sun_path, sizeof a.sun_path) != 0) {
        free(s);
        return NULL;
    }
    strcpy(s->path, a.sun_path);
    unlink(a.sun_path);
    s->lfd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (s->lfd < 0 || bind(s->lfd, (struct sockaddr *)&a, sizeof a) != 0 || listen(s->lfd, 16) != 0) {
        if (s->lfd >= 0)
            close(s->lfd);
        free(s);
        return NULL;
    }
    for (int i = 0; i < IPC_MAX_CLIENTS; i++)
        s->c[i].fd = -1;
    s->next_id = 1;
    return s;
}

int ipc_server_wait(ipc_server *s, ipc_event *ev, int timeout_ms)
{
    memset(ev, 0, sizeof *ev);
    for (;;) {
        struct pollfd p[IPC_MAX_CLIENTS + 1];
        int map[IPC_MAX_CLIENTS + 1], n = 0;
        p[n].fd = s->lfd;
        p[n].events = POLLIN;
        map[n++] = -1;
        for (int i = 0; i < IPC_MAX_CLIENTS; i++)
            if (s->c[i].fd >= 0) {
                p[n].fd = s->c[i].fd;
                p[n].events = POLLIN;
                map[n++] = i;
            }
        int r = poll(p, (nfds_t)n, timeout_ms);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            ev->kind = IPC_EV_ERROR;
            return -1;
        }
        if (r == 0) {
            ev->kind = IPC_EV_TIMEOUT;
            return 0;
        }
        for (int k = 1; k < n; k++) {
            if (!(p[k].revents & (POLLIN | POLLHUP | POLLERR)))
                continue;
            int i = map[k];
            uint8_t buf[sizeof(hhdr) + IPC_MAX_MSG];
            ssize_t got = recv(s->c[i].fd, buf, sizeof buf, 0);
            if (got <= 0) {
                close(s->c[i].fd);
                s->c[i].fd = -1;
                ev->kind = IPC_EV_DISCONNECT;
                ev->client = s->ids[i];
                ev->pid = s->c[i].pid;
                ev->uid = s->c[i].uid;
                return 0;
            }
            hhdr h;
            if ((size_t)got < sizeof h)
                continue;
            memcpy(&h, buf, sizeof h);
            if (h.len > IPC_MAX_MSG || (size_t)got != sizeof h + h.len)
                continue;
            ev->client = s->ids[i];
            ev->pid = s->c[i].pid;
            ev->uid = s->c[i].uid;
            ev->code = h.code;
            ev->value = h.value;
            ev->len = h.len;
            memcpy(ev->data, buf + sizeof h, h.len);
            if (h.kind == 2) {
                ev->kind = IPC_EV_PULSE;
                return 0;
            }
            if (h.kind == 1) {
                ev->kind = IPC_EV_MSG;
                ev->rcvid = i;
                return 0;
            }
        }
        if (p[0].revents & POLLIN) {
            int fd = accept4(s->lfd, NULL, NULL, SOCK_CLOEXEC);
            if (fd < 0)
                continue;
            int i;
            for (i = 0; i < IPC_MAX_CLIENTS && s->c[i].fd >= 0; i++)
                ;
            if (i == IPC_MAX_CLIENTS) {
                close(fd);
                continue;
            }
            struct ucred uc;
            socklen_t ul = sizeof uc;
            memset(&uc, 0, sizeof uc);
            getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &uc, &ul);
            s->c[i].fd = fd;
            s->c[i].pid = uc.pid;
            s->c[i].uid = uc.uid;
            s->ids[i] = s->next_id++;
            ev->kind = IPC_EV_CONNECT;
            ev->client = s->ids[i];
            ev->pid = uc.pid;
            ev->uid = uc.uid;
            return 0;
        }
    }
}

int ipc_reply(ipc_server *s, int rcvid, int32_t status, const void *data, size_t len)
{
    if (rcvid < 0 || rcvid >= IPC_MAX_CLIENTS || s->c[rcvid].fd < 0 || len > IPC_MAX_MSG)
        return -1;
    uint8_t buf[sizeof(hhdr) + IPC_MAX_MSG];
    hhdr h = { 3, status, 0, (uint32_t)len };
    memcpy(buf, &h, sizeof h);
    if (len)
        memcpy(buf + sizeof h, data, len);
    return send(s->c[rcvid].fd, buf, sizeof h + len, MSG_NOSIGNAL) == (ssize_t)(sizeof h + len) ? 0 : -1;
}

void ipc_server_close(ipc_server *s)
{
    if (!s)
        return;
    for (int i = 0; i < IPC_MAX_CLIENTS; i++)
        if (s->c[i].fd >= 0)
            close(s->c[i].fd);
    close(s->lfd);
    unlink(s->path);
    free(s);
}

int ipc_connect(const char *name)
{
    struct sockaddr_un a;
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    if (run_path(name, a.sun_path, sizeof a.sun_path) != 0)
        return -1;
    int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return -1;
    if (connect(fd, (struct sockaddr *)&a, sizeof a) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

int32_t ipc_send(int coid, int code, const void *data, size_t len, void *reply, size_t rlen)
{
    if (len > IPC_MAX_MSG)
        return IPC_ERR_LINK;
    uint8_t buf[sizeof(hhdr) + IPC_MAX_MSG];
    hhdr h = { 1, code, 0, (uint32_t)len };
    memcpy(buf, &h, sizeof h);
    if (len)
        memcpy(buf + sizeof h, data, len);
    if (send(coid, buf, sizeof h + len, MSG_NOSIGNAL) != (ssize_t)(sizeof h + len))
        return IPC_ERR_LINK;
    for (;;) {
        ssize_t got = recv(coid, buf, sizeof buf, 0);
        if (got < 0 && errno == EINTR)
            continue;
        if (got < (ssize_t)sizeof h)
            return IPC_ERR_LINK;
        memcpy(&h, buf, sizeof h);
        if (h.kind != 3)
            continue;
        size_t n = h.len < rlen ? h.len : rlen;
        if (reply && n)
            memcpy(reply, buf + sizeof h, n);
        return h.code;
    }
}

int ipc_pulse(int coid, int code, int32_t value)
{
    hhdr h = { 2, code, value, 0 };
    return send(coid, &h, sizeof h, MSG_DONTWAIT | MSG_NOSIGNAL) == (ssize_t)sizeof h ? 0 : -1;
}

void ipc_close(int coid)
{
    if (coid >= 0)
        close(coid);
}

#endif
