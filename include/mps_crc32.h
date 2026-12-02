#ifndef MPS_CRC32_H
#define MPS_CRC32_H

#include <stddef.h>
#include <stdint.h>

//使用CRC-32/ISO-HDLC计算一段完整数据；data为NULL时length必须为0。
uint32_t mps_crc32(const uint8_t *data, size_t length);

#endif
