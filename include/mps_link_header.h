#ifndef MPS_LINK_HEADER_H
#define MPS_LINK_HEADER_H

#include <stdbool.h>
#include <stdint.h>

#define MPS_LINK_HEADER_SIZE 24               //链路头固定字节数
#define MPS_LINK_MAX_WIRE_SIZE 267             //Payload阶段最大线路字节数
#define MPS_LINK_FLAG_HAS_DATA 0x01          //本次链路头后携带业务帧
#define MPS_LINK_FLAG_RETRANSMIT 0x02        //本次发送的是 Reliable 消息重传
#define MPS_LINK_FLAG_SESSION_RESET 0x04     //请求或确认重建链路会话
#define MPS_LINK_FLAG_LINK_ERROR 0x08        //报告链路错误并进入恢复流程

typedef struct
{
  uint8_t flags;          //链路状态位
  uint16_t valid_length;  //有效业务帧字节数
  uint16_t wire_length;   //Payload 阶段的本端线路字节数
  uint32_t tx_seq;        //本端 Reliable 消息序号
  uint32_t ack_seq;       //已接收的对端 Reliable 消息序号
  uint32_t session_id;    //当前链路会话编号
} mps_link_header_t;      //链路头的可变语义字段

typedef enum
{
  MPS_LINK_DECODE_OK,                  //解码成功
  MPS_LINK_DECODE_INVALID_ARGUMENT,    //输入或输出参数无效
  MPS_LINK_DECODE_MAGIC_INVALID,       //magic 不匹配
  MPS_LINK_DECODE_CRC_MISMATCH,        //CRC 校验失败
  MPS_LINK_DECODE_VERSION_UNSUPPORTED, //链路头协议版本不支持
  MPS_LINK_DECODE_RESERVED_INVALID,    //reserved 字段非零
  MPS_LINK_DECODE_FLAGS_INVALID,       //flags 包含未定义 bit
  MPS_LINK_DECODE_FIELDS_INVALID       //flags、长度或序号组合非法
} mps_link_decode_result_t;            //链路头解码结果

//校验字段组合并将链路头编码到固定 24 字节缓冲区。
bool mps_link_header_encode(const mps_link_header_t *header,
                            uint8_t out_bytes[MPS_LINK_HEADER_SIZE]);

//校验固定 24 字节缓冲区并还原链路头语义字段。
mps_link_decode_result_t mps_link_header_decode(
    const uint8_t bytes[MPS_LINK_HEADER_SIZE],
    mps_link_header_t *out_header);

#endif
