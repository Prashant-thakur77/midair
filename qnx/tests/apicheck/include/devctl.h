/* Declarations for the syntax check only (unverified: docs pages not reachable). */
#ifndef APICHECK_DEVCTL_H
#define APICHECK_DEVCTL_H
#include <stddef.h>
#include <sys/neutrino.h>
#define _DCMD_MISC 0x0F
#define _POSIX_DEVDIR_NONE 0
#define _POSIX_DEVDIR_TO 0x80000000
#define _POSIX_DEVDIR_FROM 0x40000000
#define _POSIX_DEVDIR_TOFROM (_POSIX_DEVDIR_TO | _POSIX_DEVDIR_FROM)
#define __DIOF(class, cmd, data) ((sizeof(data) << 16) + ((class) << 8) + (cmd) + _POSIX_DEVDIR_FROM)
#define __DIOT(class, cmd, data) ((sizeof(data) << 16) + ((class) << 8) + (cmd) + _POSIX_DEVDIR_TO)
#define __DIOTF(class, cmd, data) ((sizeof(data) << 16) + ((class) << 8) + (cmd) + _POSIX_DEVDIR_TOFROM)
#define get_device_direction(dcmd) ((dcmd) & 0xC0000000)
int devctl(int filedes, int dcmd, void *dev_data_ptr, size_t n_bytes, int *dev_info_ptr);
#endif
