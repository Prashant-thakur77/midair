/* Named shared memory. See shm.h. */
#include "shm.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

const char *midair_shm_name(const char *name, char *buf, size_t n)
{
    const char *pre = getenv("MIDAIR_SHM");
    if (!pre || !*pre)
        pre = "midair";
    snprintf(buf, n, "/%s_%s", pre, name);
    return buf;
}

void *midair_shm_map(const char *name, size_t size, int create)
{
    char nm[96];
    midair_shm_name(name, nm, sizeof nm);
    /* every process has its own uid and shares group 2000: the group needs write access whatever the umask */
    mode_t um = umask(S_IRWXO);
    int fd = shm_open(nm, create ? (O_RDWR | O_CREAT) : O_RDWR, 0660);
    umask(um);
    if (fd < 0)
        return NULL;
    struct stat st;
    if (fstat(fd, &st) != 0) {
        close(fd);
        return NULL;
    }
    if ((size_t)st.st_size < size) {
        if (!create || ftruncate(fd, (off_t)size) != 0) {
            close(fd);
            return NULL;
        }
    }
    void *p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    return p == MAP_FAILED ? NULL : p;
}

void midair_shm_unmap(void *p, size_t size)
{
    if (p)
        munmap(p, size);
}

int midair_shm_unlink(const char *name)
{
    char nm[96];
    return shm_unlink(midair_shm_name(name, nm, sizeof nm));
}
