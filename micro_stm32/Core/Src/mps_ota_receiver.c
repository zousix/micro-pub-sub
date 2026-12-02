#include "mps_ota_receiver.h"
#include "mps_ota_flash.h"
#include "mps_boot_storage.h"
#include "stm32f4xx_hal.h"

#include <string.h>

//Ready、进度、成功和失败统一编码，入队失败只保存并重试状态，不重复Flash操作。
static bool publish_status(mps_router_t *router, mps_ota_context_t *ota, uint32_t id, uint8_t state, uint16_t error, uint32_t received)
{
    if (id == 0) return false;
    uint8_t bytes[12] = {0};
    bytes[0] = (uint8_t)id;
    bytes[1] = (uint8_t)(id >> 8);
    bytes[2] = (uint8_t)(id >> 16);
    bytes[3] = (uint8_t)(id >> 24);
    bytes[4] = state;
    bytes[5] = ota->start.image_size != 0 ? (uint8_t)(received * 100 / ota->start.image_size) : 0;
    if (state == 4) bytes[5] = 100;
    bytes[6] = (uint8_t)error;
    bytes[7] = (uint8_t)(error >> 8);
    bytes[8] = (uint8_t)received;
    bytes[9] = (uint8_t)(received >> 8);
    bytes[10] = (uint8_t)(received >> 16);
    bytes[11] = (uint8_t)(received >> 24);
    memcpy(ota->pending_status, bytes, sizeof(bytes));
    bool queued = mps_router_publish(router, 0x000A, bytes, sizeof(bytes));
    ota->status_pending = !queued;
    return queued;
}

void mps_ota_receiver_expire(mps_router_t *router, mps_ota_context_t *ota)
{
    if (router == NULL || ota == NULL || !ota->active) return;
    if ((uint32_t)(HAL_GetTick() - ota->last_activity_tick) < 30000) return;
    ota->active = false;
    ota->error_code = MPS_OTA_ERROR_TIMEOUT;
    (void)publish_status(router, ota, ota->start.session_id, 5, ota->error_code, ota->received_size);
}

void mps_ota_receiver_reset_link(mps_router_t *router, mps_ota_context_t *ota)
{
    if (router == NULL || ota == NULL) return;
    mps_router_clear_received(router);
    ota->active = false; //链路换会话后不继续执行旧发送者的未完成升级。
    ota->status_pending = false;
    if (ota->reboot_pending)
    {
        //记录已提交时保留启动决定，重新发送Success，等新链路确认后复位。
        (void)publish_status(router, ota, ota->start.session_id, 4, 0, ota->received_size);
    }
}

bool mps_ota_receiver_process(mps_router_t *router, mps_ota_context_t *ota, uint32_t running_address)
{
    if (router == NULL || router->pool == NULL || ota == NULL) return false;
    if (ota->status_pending)
    {
        bool queued = mps_router_publish(router, 0x000A, ota->pending_status, sizeof(ota->pending_status));
        ota->status_pending = !queued;
        return queued;
    }

    mps_message_handle_t handle;
    mps_frame_view_t view;
    if (!mps_router_take_ota(router, &handle, &view)) return false;
    uint32_t id = 0;
    if (view.payload_length >= 4)
    {
        const uint8_t *b = view.payload;
        id = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
    }
    bool result = false;
    bool abort_session = false;
    uint16_t error = 0;
    uint32_t received = 0;

    switch (view.topic_id)
    {
        case 0x0007: //ota/start
        {
            mps_ota_start_t start;
            if (!mps_ota_start_decode(view.payload, view.payload_length, &start) ||
                start.session_id == 0 || start.image_size < 8 || start.image_size > 0x20000)
            {
                error = MPS_OTA_ERROR_ARGUMENT;
                break;
            }
            if (ota->active || ota->reboot_pending)
            {
                error = MPS_OTA_ERROR_BUSY;
                break;
            }
            mps_boot_record_t record;
            uint8_t index;
            if (mps_boot_record_load(&record, &index) != MPS_BOOT_RECORD_OK)
            {
                error = MPS_OTA_ERROR_RECORD;
                break;
            }
            if (record.pending_slot != MPS_APP_SLOT_NONE || record.trial_started)
            {
                error = MPS_OTA_ERROR_BUSY;
                break;
            }
            uint32_t version;
            if (running_address == 0x08020000 && record.confirmed_slot == MPS_APP_SLOT_A) version = record.app_a.image_version;
            else if (running_address == 0x08040000 && record.confirmed_slot == MPS_APP_SLOT_B) version = record.app_b.image_version;
            else
            {
                error = MPS_OTA_ERROR_STATE;
                break;
            }
            if (start.image_version <= version)
            {
                error = MPS_OTA_ERROR_VERSION;
                break;
            }
            if (!mps_ota_begin(ota, &start, running_address, version))
            {
                error = MPS_OTA_ERROR_STATE;
                break;
            }
            abort_session = true;
            mps_ota_flash_prepare(ota, running_address);
            FLASH_FlushCaches();
            const volatile uint8_t *flash_bytes = (const volatile uint8_t *)ota->target_address;
            for (uint32_t i = 0; i < 0x20000; i++)
            {
                if (flash_bytes[i] != 0xFF)
                {
                    error = MPS_OTA_ERROR_FLASH;
                    break;
                }
            }
            if (error != 0) break;
            ota->last_activity_tick = HAL_GetTick();
            ota->error_code = 0;
            result = publish_status(router, ota, id, 1, 0, 0);
            break;
        }
        case 0x0008: //ota/data
        case 0x0009: //ota/end
            if (ota->reboot_pending && view.topic_id == 0x0009 && id == ota->start.session_id)
            {
                result = publish_status(router, ota, id, 4, 0, ota->received_size);
                break;
            }
            if (!ota->active || id != ota->start.session_id)
            {
                error = MPS_OTA_ERROR_SESSION;
                break;
            }
            abort_session = true;
            received = ota->received_size;
            if (view.topic_id == 0x0008)
            {
                if (!mps_ota_flash_receive_data(ota, view.payload, view.payload_length, running_address))
                {
                    error = ota->error_code;
                    break;
                }
                ota->last_activity_tick = HAL_GetTick();
                result = publish_status(router, ota, id, 2, 0, ota->received_size);
            }
            else
            {
                if (!mps_ota_flash_receive_end(ota, view.payload, view.payload_length))
                {
                    error = ota->error_code;
                    break;
                }
                ota->reboot_pending = true;
                result = publish_status(router, ota, id, 4, 0, ota->received_size);
            }
            break;
        case 0x000B: //ota/cancel
            if (view.payload_length != 4 || id == 0)
            {
                error = MPS_OTA_ERROR_ARGUMENT;
                break;
            }
            if (!ota->active || id != ota->start.session_id)
            {
                //重复取消可以重发结果，不改写已确认App或待试运行决定。
                if (!ota->reboot_pending && id == ota->start.session_id && ota->pending_status[4] == 6)
                    result = publish_status(router, ota, id, 6, 0, ota->received_size);
                else error = MPS_OTA_ERROR_SESSION;
                break;
            }
            ota->active = false;
            result = publish_status(router, ota, id, 6, 0, ota->received_size);
            break;
        default:
            error = MPS_OTA_ERROR_ARGUMENT;
            break;
    }
    if (error != 0)
    {
        if (abort_session) ota->active = false;
        ota->error_code = error;
        result = publish_status(router, ota, id, 5, error, received);
    }
    mps_message_pool_release(router->pool, handle);
    return result;
}
