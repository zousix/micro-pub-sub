#include "mps_crc16.h"

//从现有 CRC 状态继续处理数据，支持分段计算。
uint16_t mps_crc16_ccitt_false_update(uint16_t crc, const uint8_t *data, size_t length)
{
  //循环下标 i 选择当前输入字节。
  for (size_t i = 0U; i < length; i++)
  {
    uint16_t aligned_byte =(uint16_t)((uint16_t)data[i] << 8U); //对齐到 CRC 高字节的输入

    crc = (uint16_t)(crc ^ aligned_byte);

    //循环下标 bit 处理当前字节的 8 个 bit。
    for (unsigned int bit = 0U; bit < 8U; bit++)
    {
      if ((crc & (uint16_t)(0x8000)) != 0U)
      {
        crc = (uint16_t)((crc << 1U) ^ (uint16_t)(0x1021));
      }
      else
      {
        crc = (uint16_t)(crc << 1U);
      }
    }
  }

  return crc;
}

//使用 CCITT-FALSE 初值计算一段完整数据。
uint16_t mps_crc16_ccitt_false(const uint8_t *data, size_t length)
{
  return mps_crc16_ccitt_false_update(
      MPS_CRC16_CCITT_FALSE_INITIAL_VALUE,
      data,
      length);
}

