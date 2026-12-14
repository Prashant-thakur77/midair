/* tryopen: try to open a path read-write and say what happened, for the
 * on-target refusal tests (scripts/target-test.sh).
 * Usage: tryopen PATH      exit 0 opened, 1 refused (errno printed), 2 usage */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: tryopen PATH\n");
        return 2;
    }
    int fd = open(argv[1], O_RDWR);
    if (fd < 0) {
        int e = errno;
        printf("{\"path\":\"%s\",\"opened\":false,\"errno\":%d,\"error\":\"%s\",\"uid\":%d}\n", argv[1], e,
               strerror(e), (int)getuid());
        return 1;
    }
    close(fd);
    printf("{\"path\":\"%s\",\"opened\":true,\"uid\":%d}\n", argv[1], (int)getuid());
    return 0;
}
