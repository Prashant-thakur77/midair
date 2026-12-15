/* Declarations from the QNX 8.0 library reference, for the syntax check only. */
#ifndef APICHECK_SYS_NEUTRINO_H
#define APICHECK_SYS_NEUTRINO_H
#include <stddef.h>
#include <stdint.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <string.h>
#include <time.h>

typedef long rcvid_t;

#define _NTO_CHF_FIXED_PRIORITY  0x0001u
#define _NTO_CHF_UNBLOCK         0x0002u
#define _NTO_CHF_THREAD_DEATH    0x0004u
#define _NTO_CHF_DISCONNECT      0x0008u
#define _NTO_CHF_COID_DISCONNECT 0x0040u
#define _NTO_CHF_PRIVATE         0x0200u

#define _NTO_SIDE_CHANNEL 0x40000000
#define _NTO_COF_CLOEXEC  0x0001

#define _PULSE_CODE_UNBLOCK     (-32)
#define _PULSE_CODE_DISCONNECT  (-33)
#define _PULSE_CODE_THREADDEATH (-34)
#define _PULSE_CODE_COIDDEATH   (-35)
#define _PULSE_CODE_MINAVAIL    0
#define _PULSE_CODE_MAXAVAIL    127

struct _pulse {
    uint16_t type;
    uint16_t subtype;
    int8_t code;
    uint8_t zero[3];
    union sigval value;
    int32_t scoid;
};

struct _cred_info {
    uid_t ruid, euid, suid;
    gid_t rgid, egid, sgid;
    uint32_t ngroups;
    gid_t grouplist[8];
};

struct _client_info {
    uint32_t nd;
    pid_t pid;
    int32_t sid;
    uint32_t flags;
    struct _cred_info cred;
};

struct _msg_info {
    uint32_t nd;
    uint32_t srcnd;
    pid_t pid;
    int32_t tid;
    int32_t chid;
    int32_t scoid;
    int32_t coid;
    int32_t priority;
    int32_t flags;
    size_t msglen;
    size_t srcmsglen;
    size_t dstmsglen;
};

int ChannelCreate(unsigned flags);
int ChannelDestroy(int chid);
int ConnectAttach(uint32_t nd, pid_t pid, int chid, unsigned index, int flags);
int ConnectDetach(int coid);
int ConnectClientInfo(int scoid, struct _client_info *info, int ngroups);
long MsgSend(int coid, const void *smsg, size_t sbytes, void *rmsg, size_t rbytes);
rcvid_t MsgReceive(int chid, void *msg, size_t bytes, struct _msg_info *info);
int MsgReply(rcvid_t rcvid, long status, const void *msg, size_t bytes);
int MsgError(rcvid_t rcvid, int error);
int MsgSendPulse(int coid, int priority, int code, long value);
uint64_t ClockCycles(void);
int ThreadCtl(int cmd, void *data);

#define _NTO_TCTL_RUNMASK_GET_AND_SET_INHERIT 11
struct _thread_runmask { int size; };
#define RMSK_SIZE(num_cpu) (((num_cpu) - 1) / (int)(8 * sizeof(unsigned)) + 1)
#define RMSK_SET(cpu, p) ((p)[(cpu) / (8 * sizeof(unsigned))] |= (1u << ((cpu) % (8 * sizeof(unsigned)))))
#define ND_LOCAL_NODE 0

/* --- unverified: written from usage in working QNX 8.0 code, docs pages not reachable --- */
#ifndef EOK
#define EOK 0
#endif
typedef struct iovec iov_t;
#define SETIOV(_iov, _addr, _len) ((_iov)->iov_base = (void *)(_addr), (_iov)->iov_len = (_len))
#define SETIOV_CONST(_iov, _addr, _len) SETIOV(_iov, _addr, _len)
long MsgSendv(int coid, const iov_t *siov, size_t sparts, const iov_t *riov, size_t rparts);
int MsgReplyv(rcvid_t rcvid, long status, const iov_t *riov, size_t rparts);
#define _NTO_TIMEOUT_RECEIVE (1 << 2)
#define SIGEV_PULSE 4
#define SIGEV_PULSE_INIT(e, c, p, cd, v) \
    (memset((e), 0, sizeof *(e)), (e)->sigev_notify = SIGEV_PULSE, (e)->sigev_signo = (c), \
     (e)->sigev_value.sival_int = (int)(v), (void)(p), (void)(cd))
int TimerTimeout(clockid_t id, int flags, const struct sigevent *notify, const uint64_t *ntime, uint64_t *otime);

#endif
