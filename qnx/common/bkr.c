/* /dev/breaker client. See bkr.h. */
#include "bkr.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ipc.h"

uint32_t midair_pin_hash(uint32_t crew_id, const char *pin)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < 4; i++) {
        h ^= (crew_id >> (8 * i)) & 0xffu;
        h *= 16777619u;
    }
    for (const char *p = pin; p && *p; p++) {
        h ^= (uint8_t)*p;
        h *= 16777619u;
    }
    return h;
}

#if defined(__QNX__)
#include <devctl.h>
#include <fcntl.h>
#include <unistd.h>

#define BKR_DCMD(c) __DIOTF(_DCMD_MISC, 0x40 + (c), uint8_t[IPC_MAX_MSG])

struct bkr_conn {
    int fd;
};

bkr_conn *bkr_open(int feeder, midair_role role)
{
    char path[32];
    snprintf(path, sizeof path, "/dev/breaker/F%d", feeder);
    int fd = open(path, O_RDWR);
    if (fd < 0)
        return NULL;
    bkr_conn *c = calloc(1, sizeof *c);
    if (!c) {
        close(fd);
        return NULL;
    }
    c->fd = fd;
    midair_hello_msg h = { (uint8_t)role, (uint8_t)feeder, { 0, 0 } };
    if (bkr_cmd(c, BKR_CMD_HELLO, &h, sizeof h, NULL, 0) != 0) {
        bkr_close(c);
        return NULL;
    }
    return c;
}

int bkr_cmd(bkr_conn *c, int cmd, const void *req, unsigned len, void *reply, unsigned rlen)
{
    uint8_t buf[IPC_MAX_MSG];
    if (!c || len > sizeof buf || rlen > sizeof buf)
        return IPC_ERR_LINK;
    memset(buf, 0, sizeof buf);
    if (len)
        memcpy(buf, req, len);
    int info = 0;
    int err = devctl(c->fd, BKR_DCMD(cmd), buf, sizeof buf, &info);
    if (err != EOK)
        return IPC_ERR_LINK;
    if (reply && rlen)
        memcpy(reply, buf, rlen);
    return info;
}

void bkr_close(bkr_conn *c)
{
    if (!c)
        return;
    close(c->fd);
    free(c);
}

#else

struct bkr_conn {
    int coid;
    int feeder;
};

typedef struct {
    uint8_t feeder;
    uint8_t pad[3];
    uint8_t body[IPC_MAX_MSG - 4];
} host_req;

bkr_conn *bkr_open(int feeder, midair_role role)
{
    int co = ipc_connect("lockoutd");
    if (co < 0)
        return NULL;
    bkr_conn *c = calloc(1, sizeof *c);
    if (!c) {
        ipc_close(co);
        return NULL;
    }
    c->coid = co;
    c->feeder = feeder;
    midair_hello_msg h = { (uint8_t)role, (uint8_t)feeder, { 0, 0 } };
    if (bkr_cmd(c, BKR_CMD_HELLO, &h, sizeof h, NULL, 0) != 0) {
        bkr_close(c);
        return NULL;
    }
    return c;
}

int bkr_cmd(bkr_conn *c, int cmd, const void *req, unsigned len, void *reply, unsigned rlen)
{
    host_req r;
    if (!c || len > sizeof r.body)
        return IPC_ERR_LINK;
    memset(&r, 0, sizeof r);
    r.feeder = (uint8_t)c->feeder;
    if (len)
        memcpy(r.body, req, len);
    return ipc_send(c->coid, cmd, &r, 4 + len, reply, rlen);
}

void bkr_close(bkr_conn *c)
{
    if (!c)
        return;
    ipc_close(c->coid);
    free(c);
}

#endif
