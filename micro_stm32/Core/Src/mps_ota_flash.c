#include "mps_ota_flash.h"
#include "mps_boot_storage.h"
#include "mps_crc32.h"
#include "stm32f4xx_hal.h"

void mps_ota_flash_prepare(const mps_ota_context_t *ota, uint32_t running_address)
{
    if (ota == NULL || !ota->active)
    {
        return;
    }

    uint32_t sector; //只允许当前运行槽对应的另一个App扇区。

    if (running_address == 0x08020000 && ota->target_address == 0x08040000)
    {
        sector = FLASH_SECTOR_6;
    }
    else if (running_address == 0x08040000 && ota->target_address == 0x08020000)
    {
        sector = FLASH_SECTOR_5;
    }
    else
    {
        return;
    }

    FLASH_EraseInitTypeDef erase = {0}; //按3.3V供电配置，擦除完整的128 KiB备用槽。
    erase.TypeErase = FLASH_TYPEERASE_SECTORS;
    erase.Sector = sector;
    erase.NbSectors = 1;
    erase.VoltageRange = FLASH_VOLTAGE_RANGE_3;

    uint32_t sector_error = UINT32_MAX; //HAL接口要求的输出参数，当前不判断其结果。

    HAL_FLASH_Unlock();
    HAL_FLASHEx_Erase(&erase, &sector_error);
    HAL_FLASH_Lock();
}

bool mps_ota_flash_write(const mps_ota_context_t *ota, const mps_ota_data_view_t *view, uint32_t running_address)
{
    if (!mps_ota_data_valid(ota, view))
    {
        return false;
    }

    bool target_is_b = running_address == 0x08020000 && ota->target_address == 0x08040000;
    bool target_is_a = running_address == 0x08040000 && ota->target_address == 0x08020000;

    if (!target_is_b && !target_is_a)
    {
        return false;
    }

    if (view->offset >= 0x20000 || view->data_length > 0x20000 - view->offset)
    {
        return false;
    }

    uint32_t address = ota->target_address + view->offset; //本块正文在备用槽中的写入起点。

    HAL_FLASH_Unlock();
    for (uint16_t i = 0; i < view->data_length; i++)
    {
        HAL_FLASH_Program(FLASH_TYPEPROGRAM_BYTE, address + i, view->data[i]);
    }
    HAL_FLASH_Lock();

    FLASH_FlushCaches(); //避免读回时使用写入前缓存的旧内容。

    const volatile uint8_t *flash_bytes = (const volatile uint8_t *)address;
    for (uint16_t i = 0; i < view->data_length; i++)
    {
        if (flash_bytes[i] != view->data[i])
        {
            return false;
        }
    }

    return true;
}

bool mps_ota_flash_receive_data(mps_ota_context_t *ota, const uint8_t *payload, size_t payload_length, uint32_t running_address)
{
    if (ota == NULL) return false;
    mps_ota_data_view_t view;
    ota->error_code = MPS_OTA_ERROR_ARGUMENT;
    if (!mps_ota_data_decode(payload, payload_length, &view)) return false;
    ota->error_code = MPS_OTA_ERROR_STATE;
    if (!mps_ota_data_valid(ota, &view)) return false;
    ota->error_code = MPS_OTA_ERROR_FLASH;
    if (!mps_ota_flash_write(ota, &view, running_address)) return false;
    ota->error_code = MPS_OTA_ERROR_STATE;
    if (!mps_ota_data_commit(ota, &view)) return false;
    ota->error_code = 0;
    return true;
}

bool mps_ota_flash_vectors_valid(const mps_ota_context_t *ota)
{
    if (ota == NULL || !ota->active)
    {
        return false;
    }

    if (ota->target_address != 0x08020000 && ota->target_address != 0x08040000)
    {
        return false;
    }

    if (ota->start.image_size < 8 || ota->start.image_size > 0x20000 ||
        ota->received_size != ota->start.image_size)
    {
        return false;
    }

    const volatile uint32_t *vectors =
        (const volatile uint32_t *)ota->target_address; //指向Flash中的向量表，不复制固件。
    uint32_t stack_top = vectors[0]; //第一个32位数是App初始栈顶。
    uint32_t reset_handler = vectors[1]; //第二个32位数是带Thumb标记的启动入口。

    if (stack_top <= 0x20000000 || stack_top > 0x20020000 || (stack_top & 7) != 0)
    {
        return false;
    }

    if ((reset_handler & 1) == 0)
    {
        return false;
    }

    uint32_t entry_address = reset_handler & ~UINT32_C(1); //去掉Thumb标记，取得实际指令地址。

    if (entry_address < ota->target_address ||
        entry_address >= ota->target_address + ota->start.image_size)
    {
        return false;
    }

    return true;
}

bool mps_ota_flash_receive_end(mps_ota_context_t *ota, const uint8_t *payload, size_t payload_length)
{
    if (ota == NULL) return false;
    ota->error_code = MPS_OTA_ERROR_ARGUMENT;
    uint32_t session_id; //结束消息所属的升级编号。

    if (!mps_ota_end_decode(payload, payload_length, &session_id))
    {
        return false;
    }

    ota->error_code = MPS_OTA_ERROR_STATE;
    if (!ota->active)
    {
        return false;
    }

    if (session_id != ota->start.session_id)
    {
        return false;
    }

    if (ota->received_size != ota->start.image_size)
    {
        return false;
    }

    ota->error_code = MPS_OTA_ERROR_ARGUMENT;
    if (ota->target_address != 0x08020000 && ota->target_address != 0x08040000)
    {
        return false;
    }

    if (ota->start.image_size < 8 || ota->start.image_size > 0x20000)
    {
        return false;
    }

    FLASH_FlushCaches(); //完整固件校验须读取最新的Flash内容。

    const uint8_t *image = (const uint8_t *)ota->target_address;
    uint32_t actual_crc = mps_crc32(image, ota->start.image_size);

    ota->error_code = MPS_OTA_ERROR_CRC;
    if (actual_crc != ota->start.image_crc32)
    {
        return false;
    }

    ota->error_code = MPS_OTA_ERROR_VECTORS;
    if (!mps_ota_flash_vectors_valid(ota))
    {
        return false;
    }

    mps_image_info_t new_image = { //只保存新固件的描述，不复制正文。
        .app_address = ota->target_address,
        .image_size = ota->start.image_size,
        .image_crc32 = actual_crc,
        .image_version = ota->start.image_version
    };

    ota->error_code = MPS_OTA_ERROR_RECORD;
    mps_boot_record_t record; //正式加载路径选出的当前有效记录。
    uint8_t index;
    mps_boot_record_status_t status = mps_boot_record_load(&record, &index);

    if (status != MPS_BOOT_RECORD_OK)
    {
        return false;
    }

    ota->error_code = MPS_OTA_ERROR_BUSY;
    if (record.pending_slot != MPS_APP_SLOT_NONE || record.trial_started)
    {
        return false;
    }

    mps_boot_record_t next_record = record; //保留已确认槽及旧固件信息，在RAM中准备新决定。
    next_record.sequence = record.sequence + 1;
    next_record.trial_started = false;

    if (ota->target_address == 0x08040000 && record.confirmed_slot == MPS_APP_SLOT_A)
    {
        next_record.app_b = new_image;
        next_record.pending_slot = MPS_APP_SLOT_B;
    }
    else if (ota->target_address == 0x08020000 && record.confirmed_slot == MPS_APP_SLOT_B)
    {
        next_record.app_a = new_image;
        next_record.pending_slot = MPS_APP_SLOT_A;
    }
    else
    {
        return false;
    }

    const mps_image_info_t *confirmed = record.confirmed_slot == MPS_APP_SLOT_A ? &record.app_a : &record.app_b;
    ota->error_code = MPS_OTA_ERROR_VERSION;
    if (new_image.image_version <= confirmed->image_version) return false;

    ota->error_code = MPS_OTA_ERROR_RECORD;
    uint8_t target_index = index == 0 ? 1 : 0; //更新另一个记录区，保留当前有效记录。
    uint8_t record_bytes[MPS_BOOT_RECORD_SIZE];

    if (!mps_boot_record_encode(&next_record, record_bytes, sizeof(record_bytes)))
    {
        return false;
    }

    if (!mps_boot_record_write(target_index, record_bytes, sizeof(record_bytes)))
    {
        return false;
    }

    mps_boot_record_t saved_record; //重新读取，确认Bootloader使用的加载路径能选中新记录。
    uint8_t saved_index;
    mps_boot_record_status_t saved_status = mps_boot_record_load(&saved_record, &saved_index);

    if (saved_status != MPS_BOOT_RECORD_OK)
    {
        return false;
    }

    if (saved_index != target_index ||
        saved_record.sequence != next_record.sequence ||
        saved_record.confirmed_slot != next_record.confirmed_slot ||
        saved_record.pending_slot != next_record.pending_slot ||
        saved_record.trial_started)
    {
        return false;
    }

    const mps_image_info_t *saved_image = saved_record.pending_slot == MPS_APP_SLOT_A ? &saved_record.app_a : &saved_record.app_b;
    if (saved_image->app_address != new_image.app_address || saved_image->image_size != new_image.image_size ||
        saved_image->image_crc32 != new_image.image_crc32 || saved_image->image_version != new_image.image_version) return false;

    ota->error_code = 0;
    ota->active = false;
    return true;
}

void mps_ota_flash_reboot(void)
{
    HAL_NVIC_SystemReset(); //系统复位后重新进入Bootloader，按启动记录选择App。
}
