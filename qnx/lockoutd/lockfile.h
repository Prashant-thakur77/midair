/* The lock file: two alternating copies of lk_image, each with a generation
 * counter and a CRC32. A write goes to the older slot and is fsync'ed before
 * the caller replies to anyone, so a power cut mid-write leaves the other
 * copy intact. At boot the newest valid copy wins; if neither is valid every
 * feeder is LOCKED. */
#ifndef MIDAIR_LOCKFILE_H
#define MIDAIR_LOCKFILE_H

#include "lock_core.h"

#define LOCKFILE_SLOT 4096

/* Read the file. Returns 1 and fills *img with the newest valid copy, 0 when
 * no valid copy exists (or no file), -1 on an I/O error other than ENOENT. */
int lockfile_read(const char *path, lk_image *img);
/* Write c's state as generation c->generation + 1 into the slot that
 * generation selects, fsync, and on success store the new generation in c.
 * Returns 0 or -1 (c->generation unchanged). */
int lockfile_write(const char *path, lk_core *c);
/* After a failed write: make sure no copy survives (zero both, or remove the
 * file), so the next boot finds no valid copy and locks every feeder. An older
 * copy that says CLOSED must never outlive a trip that could not be written.
 * Returns 0 when no valid copy is left, -1 when even that failed. */
int lockfile_invalidate(const char *path);

#endif
