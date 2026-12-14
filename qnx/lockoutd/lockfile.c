/* Lock file I/O. See lockfile.h. */
#include "lockfile.h"

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

int lockfile_read(const char *path, lk_image *img)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return errno == ENOENT ? 0 : -1;
    lk_image a, b;
    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);
    ssize_t na = pread(fd, &a, sizeof a, 0);
    ssize_t nb = pread(fd, &b, sizeof b, LOCKFILE_SLOT);
    close(fd);
    if (na != (ssize_t)sizeof a)
        memset(&a, 0, sizeof a);
    if (nb != (ssize_t)sizeof b)
        memset(&b, 0, sizeof b);
    int k = lk_image_pick(&a, &b);
    if (k < 0)
        return 0;
    *img = k == 0 ? a : b;
    return 1;
}

int lockfile_write(const char *path, lk_core *c)
{
    uint64_t gen = c->generation + 1;
    lk_image img;
    lk_image_make(c, gen, &img);
    int fd = open(path, O_RDWR | O_CREAT, 0600);
    if (fd < 0)
        return -1;
    off_t off = (off_t)((gen % 2u) * LOCKFILE_SLOT);
    ssize_t n = pwrite(fd, &img, sizeof img, off);
    int ok = n == (ssize_t)sizeof img && fsync(fd) == 0;
    close(fd);
    if (!ok)
        return -1;
    c->generation = gen;
    return 0;
}

int lockfile_invalidate(const char *path)
{
    static const uint8_t zero[sizeof(lk_image)];
    int fd = open(path, O_WRONLY);
    if (fd >= 0) {
        bool ok = pwrite(fd, zero, sizeof zero, 0) == (ssize_t)sizeof zero &&
                  pwrite(fd, zero, sizeof zero, LOCKFILE_SLOT) == (ssize_t)sizeof zero && fsync(fd) == 0;
        close(fd);
        if (ok)
            return 0;
    } else if (errno == ENOENT) {
        return 0;
    }
    return unlink(path) == 0 || errno == ENOENT ? 0 : -1;
}
