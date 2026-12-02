#include "mps_frame.h"
#include "mps_crc16.h"
#include "stddef.h"
#include "string.h"

//将调用者提供的 Topic 和 Payload 逐字段编码到消息池。
bool mps_frame_encode(mps_message_pool_t *pool,
                    mps_message_handle_t handle,
                    uint16_t topic_id,
                    const uint8_t *payload,
                    uint16_t payload_length)
{
    uint8_t* frame;       //指向消息块帧缓冲区
    uint16_t crc;         //CRC-16 计算结果
    uint16_t crc_offset;  //CRC 字段起始偏移

    //所有输入必须在写入帧之前完成校验。
    if(pool == NULL) return false;
    if(topic_id  == 0U)return false;
    if(payload_length > 256U)return false;
    if(payload_length > 0U && payload == NULL)return false;

    frame = mps_message_pool_get_frame(pool, handle);

    if (frame == NULL) return false;

    //固定头依次写入 magic、版本、消息类型和 flags。
    frame[0] = 0x4D;
    frame[1] = 0x50;
    frame[2] = 0x01;
    frame[3] = 0x01;
    frame[4] = 0x00;
    frame[5] = (uint8_t)(topic_id & 0xFF);
    frame[6] = (uint8_t)(topic_id >> 8);
    frame[7] = (uint8_t)(payload_length & 0xFF);
    frame[8] = (uint8_t)(payload_length >> 8);

    //空 Payload 允许使用 NULL，因此仅在有数据时复制。
    if(payload_length > 0)
    {
        memcpy(&frame[9], payload, payload_length);
    }

    //CRC 覆盖固定头和 Payload，不包含 CRC 字段自身。
    crc_offset = 9 + payload_length;
    crc = mps_crc16_ccitt_false(frame, crc_offset);
    
    frame[crc_offset]     =  (uint8_t)(crc & 0xFF);
    frame[crc_offset + 1] =  (uint8_t)(crc >> 8);

    //只有完整编码成功后才公布消息块的有效长度。
    return mps_message_pool_set_frame_length(pool, handle, crc_offset + 2);
}

//校验原始业务帧字节，并在成功后填写零复制视图。
mps_frame_decode_result_t mps_frame_decode_bytes(const uint8_t *frame, uint16_t frame_length, mps_frame_view_t *out_view)
{
    uint16_t payload_length;  //Payload 字节数
    uint16_t stored_crc;      //帧末携带的 CRC
    uint16_t crc_offset;      //CRC 字段起始偏移
    uint16_t calculated_crc;  //接收端重新计算的 CRC

    //参数和最小长度必须在访问帧字节之前校验。
    if(frame == NULL || out_view == NULL) return MPS_FRAME_DECODE_INVALID_ARGUMENT;
    if(frame_length < 11 || frame_length > 267) return MPS_FRAME_DECODE_LENGTH_INVALID;

    //Payload 长度必须满足协议上限并与完整帧长度严格一致。
    payload_length = (frame[7] | (frame[8]<<8));
    if(payload_length > 256 || frame_length != 11 + payload_length) return MPS_FRAME_DECODE_LENGTH_INVALID;

    //magic 不匹配时不得继续按本协议解释后续字段。
    if(frame[0] != 0x4D || frame[1] != 0x50) return MPS_FRAME_DECODE_MAGIC_INVALID;

    //先确认帧未损坏，再解释版本、类型和 flags 的语义。
    crc_offset = frame_length - 2;
    stored_crc = frame[crc_offset] | (frame[crc_offset +1] << 8);
    calculated_crc = mps_crc16_ccitt_false(frame, crc_offset);

    if(stored_crc != calculated_crc) return MPS_FRAME_DECODE_CRC_MISMATCH;

    if(frame[2] != 1) return MPS_FRAME_DECODE_VERSION_UNSUPPORTED;
    if(frame[3] != 1) return MPS_FRAME_DECODE_MESSAGE_TYPE_UNSUPPORTED;
    if(frame[4] != 0) return MPS_FRAME_DECODE_FLAGS_UNSUPPORTED;

    //所有检查通过后才更新输出，保证失败路径保留调用者原值。
    out_view->topic_id = (frame[5] | (frame[6]<<8));
    out_view->payload = &frame[9];
    out_view->payload_length = payload_length;

    return MPS_FRAME_DECODE_OK;
}

//从消息池取出完整帧，再复用原始字节解码器。
mps_frame_decode_result_t mps_frame_decode(mps_message_pool_t *pool, mps_message_handle_t handle, mps_frame_view_t *out_view)
{
    uint16_t frame_length; //完整业务帧长度
    uint8_t *frame;        //指向消息块帧缓冲区

    if(pool == NULL || out_view == NULL) return MPS_FRAME_DECODE_INVALID_ARGUMENT;
    if(!mps_message_pool_get_frame_length(pool, handle, &frame_length)) return MPS_FRAME_DECODE_INVALID_HANDLE;

    frame = mps_message_pool_get_frame(pool, handle);
    if(frame == NULL) return MPS_FRAME_DECODE_INVALID_HANDLE;

    return mps_frame_decode_bytes(frame, frame_length, out_view);
}
