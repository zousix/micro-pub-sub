#include "mps_ota.h"

#include <string.h>

//将连续4字节按小端序还原为32位整数。
static inline uint32_t read_u32_le(const uint8_t *bytes)
{
    return (uint32_t)bytes[0]
         | ((uint32_t)bytes[1] << 8)
         | ((uint32_t)bytes[2] << 16)
         | ((uint32_t)bytes[3] << 24);
}

void mps_ota_init(mps_ota_context_t *ota)
{
    if (ota == NULL)
    {
        return;
    }

    memset(ota, 0, sizeof(*ota));
}

bool mps_ota_start_decode(const uint8_t *payload, size_t payload_length, mps_ota_start_t *out_start)
{
    if (payload == NULL || out_start == NULL || payload_length != 16)
    {
        return false;
    }

    mps_ota_start_t decoded = {0}; //临时解码结果，参数错误时不修改调用者的输出。

    decoded.session_id = read_u32_le(&payload[0]);
    decoded.image_size = read_u32_le(&payload[4]);
    decoded.image_crc32 = read_u32_le(&payload[8]);
    decoded.image_version = read_u32_le(&payload[12]);

    *out_start = decoded;
    return true;
}

bool mps_ota_start_valid(const mps_ota_start_t *start, uint32_t current_version)
{
    if (start == NULL || start->session_id == 0 || start->image_size == 0 || start->image_size > 0x20000)
    {
        return false;
    }

    if (start->image_version <= current_version)
    {
        return false;
    }

    return true;
}

bool mps_ota_begin(mps_ota_context_t *ota, const mps_ota_start_t *start, uint32_t running_address, uint32_t current_version)
{
    if (ota == NULL || start == NULL)
    {
        return false;
    }

    if (ota->active || ota->reboot_pending)
    {
        return false;
    }

    if (!mps_ota_start_valid(start, current_version))
    {
        return false;
    }

    uint32_t target_address; //根据当前运行槽决定目标，不能由发送端指定任意地址。

    if (running_address == 0x08020000)
    {
        target_address = 0x08040000;
    }
    else if (running_address == 0x08040000)
    {
        target_address = 0x08020000;
    }
    else
    {
        return false;
    }

    ota->start = *start;
    ota->target_address = target_address;
    ota->received_size = 0;
    ota->active = true;

    return true;
}

bool mps_ota_data_decode(const uint8_t *payload, size_t payload_length, mps_ota_data_view_t *out_view)
{
    if (payload == NULL || out_view == NULL || payload_length < 9 || payload_length > 256)
    {
        return false;
    }

    mps_ota_data_view_t decoded = {0}; //临时视图，参数错误时保持调用者输出不变。

    decoded.session_id = read_u32_le(&payload[0]);
    decoded.offset = read_u32_le(&payload[4]);
    decoded.data = &payload[8];
    decoded.data_length = (uint16_t)(payload_length - 8);

    *out_view = decoded;
    return true;
}

bool mps_ota_data_valid(const mps_ota_context_t *ota, const mps_ota_data_view_t *view)
{
    if (ota == NULL || view == NULL || !ota->active)
    {
        return false;
    }

    if (view->session_id != ota->start.session_id)
    {
        return false;
    }

    if (view->data == NULL || view->data_length == 0 || view->data_length > 248)
    {
        return false;
    }

    if (view->offset != ota->received_size)
    {
        return false;
    }

    if (ota->received_size > ota->start.image_size)
    {
        return false;
    }

    uint32_t remaining = ota->start.image_size - ota->received_size; //声明的固件总长中尚未写入的字节数。

    if (view->data_length > remaining)
    {
        return false;
    }

    return true;
}

bool mps_ota_data_commit(mps_ota_context_t *ota, const mps_ota_data_view_t *view)
{
    if (!mps_ota_data_valid(ota, view))
    {
        return false;
    }

    //调用者须先完成这块正文的Flash写入及必要校验；这里仅推进RAM中的进度。
    ota->received_size += view->data_length;
    return true;
}

bool mps_ota_end_decode(const uint8_t *payload, size_t payload_length, uint32_t *out_session_id)
{
    if (payload == NULL || out_session_id == NULL || payload_length != 4)
    {
        return false;
    }

    *out_session_id = read_u32_le(payload);
    return true;
}
