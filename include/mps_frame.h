#ifndef MPS_FRAME_H
#define MPS_FRAME_H

#include "mps_message_pool.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct 
{
  uint16_t topic_id;          //Topic 编号
  const uint8_t *payload;     //指向 frame[] 内部的 Payload
  uint16_t payload_length;    //Payload 字节数
} mps_frame_view_t;           //零复制解码视图

typedef enum
{
  MPS_FRAME_DECODE_OK,                       //解码成功
  MPS_FRAME_DECODE_INVALID_ARGUMENT,         //输入或输出参数无效
  MPS_FRAME_DECODE_INVALID_HANDLE,           //消息句柄无效或已过期
  MPS_FRAME_DECODE_LENGTH_INVALID,           //帧长度或 Payload 长度无效
  MPS_FRAME_DECODE_MAGIC_INVALID,            //magic 不匹配
  MPS_FRAME_DECODE_CRC_MISMATCH,             //CRC 校验失败
  MPS_FRAME_DECODE_VERSION_UNSUPPORTED,      //协议版本不支持
  MPS_FRAME_DECODE_MESSAGE_TYPE_UNSUPPORTED, //消息类型不支持
  MPS_FRAME_DECODE_FLAGS_UNSUPPORTED         //flags 不支持
} mps_frame_decode_result_t;                 //业务帧解码结果

//将 Topic 和 Payload 编码到已有消息块，并记录完整帧长度。
bool mps_frame_encode(mps_message_pool_t *pool, mps_message_handle_t handle, uint16_t topic_id, const uint8_t *payload, uint16_t payload_length);

//校验已有消息块并返回指向其内部 Payload 的只读视图。
mps_frame_decode_result_t mps_frame_decode(mps_message_pool_t *pool, mps_message_handle_t handle, mps_frame_view_t *out_view);

//校验DMA接收的原始业务帧，返回指向该字节缓冲区内部Payload的只读视图。
mps_frame_decode_result_t mps_frame_decode_bytes(const uint8_t *frame, uint16_t frame_length, mps_frame_view_t *out_view);


#endif 
