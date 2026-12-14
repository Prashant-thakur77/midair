/* Real-time set-up. See rt.h. */
#include "rt.h"

#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#if defined(__QNX__)
#include <sys/neutrino.h>
#include <sys/syspage.h>
#endif

rt_result rt_setup(int prio, uint32_t cores)
{
    rt_result r = { 0, 0, 0 };
    r.mlock_ok = mlockall(MCL_CURRENT | MCL_FUTURE) == 0;
    struct sched_param sp;
    memset(&sp, 0, sizeof sp);
    sp.sched_priority = prio;
    r.fifo_ok = pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp) == 0;
#if defined(__QNX__)
    if (cores) {
        int ncpu = _syspage_ptr->num_cpu;
        int sz = RMSK_SIZE(ncpu);
        unsigned buf[1 + 2 * 8];
        if (sz <= 8) {
            memset(buf, 0, sizeof buf);
            buf[0] = (unsigned)sz;
            unsigned *run = &buf[1], *inherit = &buf[1 + sz];
            for (int c = 0; c < ncpu && c < 32; c++)
                if (cores >> c & 1u) {
                    RMSK_SET(c, run);
                    RMSK_SET(c, inherit);
                }
            r.runmask_ok = ThreadCtl(_NTO_TCTL_RUNMASK_GET_AND_SET_INHERIT, buf) != -1;
        }
    }
#else
    (void)cores;
#endif
    return r;
}

const char *rt_describe(const rt_result *r, char *buf, unsigned n)
{
    snprintf(buf, n, "mlockall %s, SCHED_FIFO %s, runmask %s", r->mlock_ok ? "ok" : "refused",
             r->fifo_ok ? "ok" : "refused", r->runmask_ok ? "ok" : "not applied");
    return buf;
}
