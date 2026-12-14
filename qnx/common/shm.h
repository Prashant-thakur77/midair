/* Named shared memory (POSIX shm_open + mmap on QNX and on the host).
 * Names get a prefix from $MIDAIR_SHM (default "midair") so parallel host
 * tests do not collide. */
#ifndef MIDAIR_SHM_H
#define MIDAIR_SHM_H

#include <stddef.h>

/* Map name with size bytes. create != 0 creates (and zero-fills a new
 * object); otherwise the object must exist. Returns NULL on failure. */
void *midair_shm_map(const char *name, size_t size, int create);
void midair_shm_unmap(void *p, size_t size);
int midair_shm_unlink(const char *name);
/* Full name with prefix, for logs. */
const char *midair_shm_name(const char *name, char *buf, size_t n);

#endif
