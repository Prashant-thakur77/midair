/* CRC-32 (IEEE 802.3, reflected polynomial 0xEDB88320), used for the lock file. */
#ifndef MIDAIR_CRC32_H
#define MIDAIR_CRC32_H

#include <stddef.h>
#include <stdint.h>

/* Continue a CRC: pass 0 for the first block. */
uint32_t crc32_update(uint32_t crc, const void *data, size_t len);

#endif
