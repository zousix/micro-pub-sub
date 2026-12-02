#include "mps_crc32.h"

uint32_t mps_crc32(const uint8_t *data, size_t length)
{
  uint32_t crc = UINT32_C(0xFFFFFFFF); //CRC-32/ISO-HDLC初值

  for (size_t i = 0; i < length; i++)
  {
    crc ^= data[i];

    for (unsigned int bit = 0; bit < 8; bit++)
    {
      if ((crc & UINT32_C(1)) != 0)
      {
        crc = (crc >> 1) ^ UINT32_C(0xEDB88320);
      }
      else
      {
        crc >>= 1;
      }
    }
  }

  return crc ^ UINT32_C(0xFFFFFFFF);
}
