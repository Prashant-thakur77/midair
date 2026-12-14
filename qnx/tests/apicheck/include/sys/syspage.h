/* Declarations from the QNX 8.0 library reference, for the syntax check only. */
#ifndef APICHECK_SYS_SYSPAGE_H
#define APICHECK_SYS_SYSPAGE_H
#include <stdint.h>
struct qtime_entry { uint64_t cycles_per_sec; };
struct syspage_entry { uint16_t num_cpu; };
extern struct syspage_entry *_syspage_ptr;
extern struct qtime_entry *apicheck_qtime;
#define SYSPAGE_ENTRY(name) apicheck_##name
#endif
