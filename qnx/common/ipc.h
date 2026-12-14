/* Local message passing between MIDAIR processes.
 *
 * QNX: a named channel (name_attach / name_open), MsgSend / MsgReceive /
 * MsgReply, pulses with MsgSendPulse, and the kernel's disconnect pulse when
 * a client process dies.
 * Host: a UNIX SOCK_SEQPACKET socket per server under $MIDAIR_RUN (default
 * /tmp/midair-run); a closed socket is the disconnect, SO_PEERCRED the client
 * credentials. Same semantics: send blocks until the server replies; pulses
 * never block. */
#ifndef MIDAIR_IPC_H
#define MIDAIR_IPC_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#define IPC_MAX_MSG 512
#define IPC_MAX_CLIENTS 32

typedef enum {
    IPC_EV_TIMEOUT = 0,
    IPC_EV_CONNECT,         /* a client attached */
    IPC_EV_MSG,             /* a request: reply with ipc_reply() */
    IPC_EV_PULSE,           /* a one-way notification: code, value */
    IPC_EV_DISCONNECT,      /* the client's connection is gone (exit, crash, kill) */
    IPC_EV_ERROR
} ipc_ev_kind;

typedef struct {
    ipc_ev_kind kind;
    int client;             /* connection id: stable from CONNECT to DISCONNECT */
    int rcvid;              /* pass to ipc_reply() for IPC_EV_MSG */
    int code;               /* request type or pulse code */
    int32_t value;          /* pulse value */
    pid_t pid;              /* sender pid (when known) */
    uid_t uid;              /* sender effective uid (when known) */
    uint32_t len;
    uint8_t data[IPC_MAX_MSG];
} ipc_event;

typedef struct ipc_server ipc_server;

/* Server. name is a short word ("lockoutd", "feeder3"). */
ipc_server *ipc_server_open(const char *name);
/* Wait for the next event; timeout_ms < 0 waits forever. */
int ipc_server_wait(ipc_server *s, ipc_event *ev, int timeout_ms);
int ipc_reply(ipc_server *s, int rcvid, int32_t status, const void *data, size_t len);
void ipc_server_close(ipc_server *s);

/* Client. Returns a connection id >= 0 or -1. */
int ipc_connect(const char *name);
/* Send request code with data; wait for the reply. Returns the server's
 * status (>= 0 accepted, < 0 refusal code) or IPC_ERR_LINK when the server
 * is gone. Reply data is copied to reply (at most rlen bytes). */
int32_t ipc_send(int coid, int code, const void *data, size_t len, void *reply, size_t rlen);
/* One-way notification; never blocks. 0 or -1. */
int ipc_pulse(int coid, int code, int32_t value);
void ipc_close(int coid);

#define IPC_ERR_LINK (-1000)

#endif
