#include "mps_boot_flash.h"
#include "mps_boot.h"

//首次建立基准记录只由Bootloader执行；通用Flash读写在STM32共用模块中。
bool mps_boot_record_initialize(const mps_image_info_t *app_a_info)
{
    if (app_a_info == NULL || app_a_info->app_address != 0x08020000)
    {
        return false;
    }

    mps_boot_record_t saved_record; //加载当前记录，初始化后也用于读回确认。
    uint8_t saved_index; //只有加载返回OK时才使用。
    mps_boot_record_status_t status = mps_boot_record_load(&saved_record, &saved_index);

    if (status == MPS_BOOT_RECORD_OK)
    {
        return true;
    }

    if (status != MPS_BOOT_RECORD_EMPTY)
    {
        return false;
    }

    if (!mps_boot_image_valid(app_a_info))
    {
        return false;
    }

    mps_boot_record_t initial_record =
    {
        .sequence = 1,
        .app_a = *app_a_info,
        .app_b =
        {
            .app_address = 0x08040000,
            .image_size = 0
        },
        .confirmed_slot = MPS_APP_SLOT_A,
        .pending_slot = MPS_APP_SLOT_NONE,
        .trial_started = false
    };

    uint8_t bytes[MPS_BOOT_RECORD_SIZE]; //未提交记录的编码结果。

    if (!mps_boot_record_encode(&initial_record, bytes, sizeof(bytes)))
    {
        return false;
    }

    if (!mps_boot_record_write(0, bytes, sizeof(bytes)))
    {
        return false;
    }

    status = mps_boot_record_load(&saved_record, &saved_index);

    if (status != MPS_BOOT_RECORD_OK)
    {
        return false;
    }

    if (saved_index != 0 || saved_record.sequence != initial_record.sequence)
    {
        return false;
    }

    return true;
}
