#ifndef MPS_BOOT_CONFIRM_H
#define MPS_BOOT_CONFIRM_H

#include <stdbool.h>

//App主动确认启动；本函数只负责将当前待试运行槽提交为已确认槽。
//调用者必须独占Flash更新、暂停SPI事务及相关任务，并保持HAL时基中断可用。
//当前在Transport任务首次循环前调用，仅采用基本初始化完成并进入任务的确认条件。
//不代表传感器等全部业务已经验证；后续业务运行期间不能未经协调重复调用。
//已确认且没有待试运行槽时直接成功；未获试运行授权、记录异常或提交失败时返回false。
bool mps_boot_confirm_running(void);

#endif
