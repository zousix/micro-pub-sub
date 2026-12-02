#ifndef MPS_BOOT_STORAGE_H
#define MPS_BOOT_STORAGE_H

#include "mps_boot_record.h"

//STM32平台接口；调用擦写前须初始化HAL并保持其时基中断可用。
//调用者须独占Flash和启动记录更新流程，并安排SPI等业务的安全停顿窗口。
//不能从ISR或屏蔽时基中断的临界区调用，不自动暂停任务或外部SPI主机。

//记录区索引0/1只映射Sector 2/3；调用者负责保留当前有效区。
bool mps_boot_record_erase(uint8_t index);

//输入为64字节未提交记录；先复制校验，再擦除目标区、编程、读回和提交。
//不选择目标区或递增序号；失败时目标区可能已改变，另一区保持不动。
bool mps_boot_record_write(uint8_t index, const uint8_t *bytes, size_t length);

//只读两个固定记录区；只有OK时更新输出，不自动初始化或擦写。
mps_boot_record_status_t mps_boot_record_load(mps_boot_record_t *out_record, uint8_t *out_index);

#endif
