#ifndef MPS_CRC16_H
#define MPS_CRC16_H

#include <stddef.h>
#include <stdint.h>

#define MPS_CRC16_CCITT_FALSE_INITIAL_VALUE UINT16_C(0xFFFF) //CRC-16/CCITT-FALSE 初值

//从给定 CRC 状态开始增量处理一段数据。
uint16_t mps_crc16_ccitt_false_update(uint16_t crc,
                                      const uint8_t *data,
                                      size_t length);

//使用标准初值一次计算完整数据的 CRC。
uint16_t mps_crc16_ccitt_false(const uint8_t *data, size_t length);

#endif
