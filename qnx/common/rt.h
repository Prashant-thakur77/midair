/* Real-time set-up for MIDAIR processes: lock memory, SCHED_FIFO priority,
 * and on QNX the CPU run mask (inherited by threads created later). */
#ifndef MIDAIR_RT_H
#define MIDAIR_RT_H

#include <stdint.h>

typedef struct {
    int mlock_ok;       /* mlockall succeeded */
    int fifo_ok;        /* SCHED_FIFO at the requested priority */
    int runmask_ok;     /* run mask applied (QNX only) */
} rt_result;

/* prio: SCHED_FIFO priority from PLAN 6.1 (lockoutd 54, samplerd 52,
 * feederd 50, edged 46, linecheck 40, recorder 20, crewd 12, labeller 8).
 * cores: bit mask of CPUs (0 = leave as is). Never fails hard: on a host
 * without privileges the result says what was not applied. */
rt_result rt_setup(int prio, uint32_t cores);
/* One line describing the result, for the process log. */
const char *rt_describe(const rt_result *r, char *buf, unsigned n);

/* Priorities (PLAN 6.1). */
#define RT_PRIO_LOCKOUTD 54
#define RT_PRIO_SAMPLERD 52
#define RT_PRIO_FEEDERD 50
#define RT_PRIO_EDGED 46
#define RT_PRIO_LINECHECK 40
#define RT_PRIO_RECORDER 20
#define RT_PRIO_CREWD 12
#define RT_PRIO_LABELLER 8
#define RT_CORES_PROTECTION 0xEu    /* cores 1-3 */
#define RT_CORES_SERVICE 0x1u       /* core 0 */

#endif
