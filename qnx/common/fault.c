/* See fault.h. */
#include "fault.h"

#ifdef MIDAIR_FAULT_HOOKS
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

bool fault_enabled(void)
{
    const char *d = getenv("MIDAIR_FAULT_DIR");
    return d && *d;
}

bool fault_armed(const char *name)
{
    const char *d = getenv("MIDAIR_FAULT_DIR");
    if (!d || !*d)
        return false;
    char path[256];
    snprintf(path, sizeof path, "%s/%s", d, name);
    return unlink(path) == 0;   /* one firing per trigger file */
}
#endif
