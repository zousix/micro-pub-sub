#include "mps_boot_confirm.h"
#include "mps_boot_storage.h"
#include "stm32f407xx.h"

extern const uint32_t g_pfnVectors[]; //App启动文件定义的向量表，由当前应用链接脚本确定位置。

bool mps_boot_confirm_running(void)
{
    //Flash阻塞操作须在任务/主线程上下文执行，并保持HAL毫秒时基可用。
    if (__get_IPSR() != 0 || __get_PRIMASK() != 0 || __get_BASEPRI() != 0 || __get_FAULTMASK() != 0)
    {
        return false;
    }

    uintptr_t vector_address = (uintptr_t)g_pfnVectors; //取向量表本身的地址，不读取表中栈顶值。
    mps_app_slot_t running_slot; //当前实际运行的应用槽，不能由调用者任意指定。

    if (vector_address == 0x08020000)
    {
        running_slot = MPS_APP_SLOT_A;
    }
    else if (vector_address == 0x08040000)
    {
        running_slot = MPS_APP_SLOT_B;
    }
    else
    {
        return false;
    }

    mps_boot_record_t record; //当前选中的启动记录。
    uint8_t index; //当前有效记录区编号。
    mps_boot_record_status_t status = mps_boot_record_load(&record, &index);

    if (status != MPS_BOOT_RECORD_OK)
    {
        return false;
    }

    //正常已确认启动不重复擦写Flash。
    if (record.confirmed_slot == running_slot && record.pending_slot == MPS_APP_SLOT_NONE)
    {
        return true;
    }

    //只能确认当前实际运行、且Bootloader已经安排试运行的候选槽。
    if (record.pending_slot != running_slot || !record.trial_started)
    {
        return false;
    }

    mps_boot_record_t confirm_record = record; //在RAM中准备确认决定，保留两份镜像信息。
    confirm_record.sequence = record.sequence + 1;
    confirm_record.confirmed_slot = running_slot;
    confirm_record.pending_slot = MPS_APP_SLOT_NONE;
    confirm_record.trial_started = false;

    uint8_t target_index = index == 0 ? 1 : 0; //保留当前有效记录，更新另一区。
    uint8_t confirm_bytes[MPS_BOOT_RECORD_SIZE]; //未提交记录的编码结果。

    if (!mps_boot_record_encode(&confirm_record, confirm_bytes, sizeof(confirm_bytes)))
    {
        return false;
    }

    if (!mps_boot_record_write(target_index, confirm_bytes, sizeof(confirm_bytes)))
    {
        return false;
    }

    mps_boot_record_t saved_record; //通过正式加载路径验证已提交的确认记录。
    uint8_t saved_index; //重新选中的记录区编号。
    mps_boot_record_status_t saved_status = mps_boot_record_load(&saved_record, &saved_index);

    return saved_status == MPS_BOOT_RECORD_OK &&
           saved_index == target_index &&
           saved_record.sequence == confirm_record.sequence &&
           saved_record.confirmed_slot == running_slot &&
           saved_record.pending_slot == MPS_APP_SLOT_NONE &&
           !saved_record.trial_started;
}
