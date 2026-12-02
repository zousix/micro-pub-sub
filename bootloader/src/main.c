#include "mps_boot.h"
#include "mps_boot_flash.h"
#include "stm32f4xx_hal.h"

//对应2026-11-11构建的App A原始bin；重新生成应用后需同步更新长度和CRC32。
static const mps_image_info_t app_a_info =
{
    .app_address = 0x08020000, //App A槽起始地址
    .image_size = 54836, //本次固件有效字节数
    .image_crc32 = 0xCA984667, //本次原始bin的整体CRC32
    .image_version = 2 //为本次固件指定的版本号
};

int main(void)
{
    //沿用复位后的HSI时钟；HAL建立Bootloader自己的1ms SysTick时基。
    if (HAL_Init() != HAL_OK)
    {
        goto stop;
    }

    mps_boot_record_t record; //仅在加载返回OK后读取其中字段。
    uint8_t index; //当前选中的记录区索引。
    mps_boot_record_status_t status = mps_boot_record_load(&record, &index);

    if (status == MPS_BOOT_RECORD_EMPTY)
    {
        //只在两个记录位置都为空白时，验证App A并建立第一份启动记录。
        if (!mps_boot_record_initialize(&app_a_info))
        {
            goto stop;
        }

        status = mps_boot_record_load(&record, &index);
    }

    if (status != MPS_BOOT_RECORD_OK)
    {
        goto stop;
    }

    //首次试运行：先验证候选镜像并持久化试运行标记，再进入候选App。
    if (record.pending_slot != MPS_APP_SLOT_NONE && !record.trial_started)
    {
        const mps_image_info_t *pending_image = record.pending_slot == MPS_APP_SLOT_A ? &record.app_a : &record.app_b; //候选槽的镜像信息。

        if (!mps_boot_image_valid(pending_image))
        {
            goto stop;
        }

        mps_boot_record_t trial_record = record; //保留已确认槽及两份镜像信息，只更新序号和试运行标记。
        trial_record.sequence = record.sequence + 1;
        trial_record.trial_started = true;

        uint8_t target_index = index == 0 ? 1 : 0; //保留当前有效区，在另一区写入新记录。
        uint8_t trial_bytes[MPS_BOOT_RECORD_SIZE]; //本次试运行记录的64字节编码。

        if (!mps_boot_record_encode(&trial_record, trial_bytes, sizeof(trial_bytes)))
        {
            goto stop;
        }

        if (!mps_boot_record_write(target_index, trial_bytes, sizeof(trial_bytes)))
        {
            goto stop;
        }

        mps_boot_record_t saved_record; //正式读取流程重新选中的记录。
        uint8_t saved_index; //重新选中的记录区编号。
        mps_boot_record_status_t saved_status = mps_boot_record_load(&saved_record, &saved_index);

        if (saved_status != MPS_BOOT_RECORD_OK ||
            saved_index != target_index ||
            saved_record.sequence != trial_record.sequence ||
            saved_record.pending_slot != trial_record.pending_slot ||
            !saved_record.trial_started)
        {
            goto stop;
        }

        mps_boot_jump(pending_image->app_address);
    }

    //已安排过试运行却未完成健康确认：撤销待试运行状态，回到已确认槽。
    if (record.pending_slot != MPS_APP_SLOT_NONE && record.trial_started)
    {
        const mps_image_info_t *confirmed_image = record.confirmed_slot == MPS_APP_SLOT_A ? &record.app_a : &record.app_b; //可靠旧固件的镜像信息。

        if (!mps_boot_image_valid(confirmed_image))
        {
            goto stop;
        }

        mps_boot_record_t rollback_record = record; //在RAM中准备回退决定，保留已确认槽及镜像信息。
        rollback_record.sequence = record.sequence + 1;
        rollback_record.pending_slot = MPS_APP_SLOT_NONE;
        rollback_record.trial_started = false;

        uint8_t target_index = index == 0 ? 1 : 0; //回退记录也写另一区，保留原有效记录。
        uint8_t rollback_bytes[MPS_BOOT_RECORD_SIZE]; //回退记录的编码结果。

        if (!mps_boot_record_encode(&rollback_record, rollback_bytes, sizeof(rollback_bytes)))
        {
            goto stop;
        }

        if (!mps_boot_record_write(target_index, rollback_bytes, sizeof(rollback_bytes)))
        {
            goto stop;
        }

        mps_boot_record_t saved_record; //重新加载后选中的回退记录。
        uint8_t saved_index; //重新选中的记录区编号。
        mps_boot_record_status_t saved_status = mps_boot_record_load(&saved_record, &saved_index);

        if (saved_status != MPS_BOOT_RECORD_OK ||
            saved_index != target_index ||
            saved_record.sequence != rollback_record.sequence ||
            saved_record.confirmed_slot != rollback_record.confirmed_slot ||
            saved_record.pending_slot != MPS_APP_SLOT_NONE ||
            saved_record.trial_started)
        {
            goto stop;
        }

        mps_boot_jump(confirmed_image->app_address);
    }

    const mps_image_info_t *image; //指向所选槽的镜像信息，不复制或读取固件内容。

    if (record.confirmed_slot == MPS_APP_SLOT_A)
    {
        image = &record.app_a;
    }
    else if (record.confirmed_slot == MPS_APP_SLOT_B)
    {
        image = &record.app_b;
    }
    else
    {
        goto stop;
    }

    if (mps_boot_image_valid(image))
    {
        mps_boot_jump(image->app_address);
    }

stop:
    //初始化、记录检查或镜像检查失败时停留在Bootloader，不自动覆盖损坏或冲突记录。
    while (1)
    {
    }
}
