/* Fault-injection hooks for the fault campaign (ARCHITECTURE §4, host/eval/faults.py).
 * Compiled in only with the CMake option MIDAIR_FAULT_HOOKS, and live only when
 * the environment names a trigger directory (MIDAIR_FAULT_DIR). Images for
 * service are built without them. */
#ifndef MIDAIR_FAULT_H
#define MIDAIR_FAULT_H

#include <stdbool.h>

#ifdef MIDAIR_FAULT_HOOKS
/* True once when $MIDAIR_FAULT_DIR/<name> exists; the file is removed. */
bool fault_armed(const char *name);
/* True when hooks are live in this process (the trigger directory is set). */
bool fault_enabled(void);
#else
static inline bool fault_armed(const char *name)
{
    (void)name;
    return false;
}
static inline bool fault_enabled(void)
{
    return false;
}
#endif

#endif
