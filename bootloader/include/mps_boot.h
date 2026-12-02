#ifndef MPS_BOOT_H
#define MPS_BOOT_H

#include "mps_image.h"

#include <stdbool.h>
#include <stdint.h>

//检查App槽地址范围及初始栈顶、Reset_Handler入口是否合法；app_size单位为字节。
//仅用于STM32目标端，读取向量前必须验证地址范围；不执行跳转，也不验证完整镜像CRC。
bool mps_boot_vectors_valid(uint32_t app_address, uint32_t app_size);

//检查镜像信息、整体CRC32、启动向量及入口实际范围；仅用于STM32端，不执行跳转。
bool mps_boot_image_valid(const mps_image_info_t *info);

//调用前须完成槽范围和启动向量检查；仅从复位后使用MSP的特权线程模式调用。
//要求App沿用入口第一条指令设置SP为_estack的启动文件，栈顶向量与_estack须一致。
//当前Bootloader未启用外设；App须自行恢复中断响应。交接后不返回，尚未接入main或实机验证。
_Noreturn void mps_boot_jump(uint32_t app_address);

#endif
