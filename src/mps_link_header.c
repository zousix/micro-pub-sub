#include "mps_link_header.h"

#include "mps_crc16.h"

#include <stddef.h>

//检查链路头字段组合是否符合 v1 协议。
static bool mps_link_header_fields_valid(const mps_link_header_t *header)
{
  if ((header->flags & 0xF0) != 0) return false;

  if ((header->flags & MPS_LINK_FLAG_HAS_DATA) == 0)
  {
    if (header->valid_length != 0) return false;
    if (header->wire_length != 0) return false;
    if (header->tx_seq != 0) return false;
  }
  else
  {
    if (header->valid_length < 11) return false;
    if (header->valid_length > 267) return false;
    if (header->wire_length != header->valid_length) return false;
  }

  if ((header->flags & MPS_LINK_FLAG_RETRANSMIT) != 0)
  {
    if ((header->flags & MPS_LINK_FLAG_HAS_DATA) == 0) return false;
    if (header->tx_seq == 0) return false;
  }

  if ((header->flags & MPS_LINK_FLAG_SESSION_RESET) != 0)
  {
    if ((header->flags & MPS_LINK_FLAG_HAS_DATA) != 0) return false;
    if (header->valid_length != 0) return false;
    if (header->wire_length != 0) return false;
    if (header->tx_seq != 0) return false;
    if (header->ack_seq != 0) return false;
  }

  if ((header->flags & MPS_LINK_FLAG_LINK_ERROR) != 0)
  {
    if ((header->flags & MPS_LINK_FLAG_HAS_DATA) != 0) return false;
    if (header->valid_length != 0) return false;
    if (header->wire_length != 0) return false;
    if (header->tx_seq != 0) return false;
  }

  return true;
}

//校验字段组合并将链路头编码到固定 24 字节缓冲区。
bool mps_link_header_encode(const mps_link_header_t *header,
                            uint8_t out_bytes[MPS_LINK_HEADER_SIZE])
{
  uint16_t crc;

  //输入结构体和输出缓冲区都必须有效。
  if (header == NULL || out_bytes == NULL) return false;
  if (!mps_link_header_fields_valid(header)) return false;

  //链路头前四字节依次为 magic、版本和 flags。
  out_bytes[0] = 0x4D;
  out_bytes[1] = 0x4C;
  out_bytes[2] = 0x01;
  out_bytes[3] = header->flags;

  out_bytes[4] = header->valid_length & 0xFF;
  out_bytes[5] = header->valid_length >> 8;
  out_bytes[6] = header->wire_length & 0xFF;
  out_bytes[7] = header->wire_length >> 8;

  out_bytes[8] = header->tx_seq & 0xFF;
  out_bytes[9] = (header->tx_seq >>8) & 0xFF;
  out_bytes[10] = (header->tx_seq >>16) & 0xFF;
  out_bytes[11] = header->tx_seq >>24;

  out_bytes[12] = header->ack_seq & 0xFF;
  out_bytes[13] = (header->ack_seq >> 8) & 0xFF;
  out_bytes[14] = (header->ack_seq >> 16) & 0xFF;
  out_bytes[15] = header->ack_seq >> 24;

  out_bytes[16] = header->session_id & 0xFF;
  out_bytes[17] = (header->session_id >> 8) & 0xFF;
  out_bytes[18] = (header->session_id >> 16) & 0xFF;
  out_bytes[19] = header->session_id >> 24;

  out_bytes[20] = 0;
  out_bytes[21] = 0;

  crc =  mps_crc16_ccitt_false(out_bytes, 22);
  out_bytes[22] = crc & 0xFF;
  out_bytes[23] = crc >> 8;

  return true;
}

//校验固定 24 字节缓冲区并还原链路头语义字段。
mps_link_decode_result_t mps_link_header_decode(
    const uint8_t bytes[MPS_LINK_HEADER_SIZE],
    mps_link_header_t *out_header)
{
  uint16_t stored_crc;      //链路头末尾携带的 CRC
  uint16_t calculated_crc;  //接收端重新计算的 CRC

  mps_link_header_t decoded; //临时保存还原后的链路头字段

  //输入缓冲区和输出结构体都必须有效。
  if (bytes == NULL || out_header == NULL) return MPS_LINK_DECODE_INVALID_ARGUMENT;

  if (bytes[0] != 0x4D || bytes[1] != 0x4C) return MPS_LINK_DECODE_MAGIC_INVALID;

  stored_crc = bytes[22] | (bytes[23] << 8);
  calculated_crc = mps_crc16_ccitt_false(bytes, 22);

  if (stored_crc != calculated_crc) return MPS_LINK_DECODE_CRC_MISMATCH;
  if (bytes[2] != 1) return MPS_LINK_DECODE_VERSION_UNSUPPORTED;
  if (bytes[20] != 0 || bytes[21] != 0) return MPS_LINK_DECODE_RESERVED_INVALID;

  decoded.flags = bytes[3];
  decoded.valid_length = bytes[4] | (bytes[5] << 8);
  decoded.wire_length = bytes[6] | (bytes[7] << 8);

  decoded.tx_seq =
      (uint32_t)bytes[8]
      | ((uint32_t)bytes[9] << 8)
      | ((uint32_t)bytes[10] << 16)
      | ((uint32_t)bytes[11] << 24);
  decoded.ack_seq =
      (uint32_t)bytes[12]
      | ((uint32_t)bytes[13] << 8)
      | ((uint32_t)bytes[14] << 16)
      | ((uint32_t)bytes[15] << 24);
  decoded.session_id =
      (uint32_t)bytes[16]
      | ((uint32_t)bytes[17] << 8)
      | ((uint32_t)bytes[18] << 16)
      | ((uint32_t)bytes[19] << 24);

  if ((decoded.flags & 0xF0) != 0) return MPS_LINK_DECODE_FLAGS_INVALID;
  if (!mps_link_header_fields_valid(&decoded)) return MPS_LINK_DECODE_FIELDS_INVALID;

  //所有检查通过后才一次性更新输出结构体。
  *out_header = decoded;
  return MPS_LINK_DECODE_OK;
}
