#ifndef MPS_BOOT_FLASH_H
#define MPS_BOOT_FLASH_H

#include "mps_boot_storage.h"

//首次只支持以已验证的App A建立基准记录；须先完成HAL初始化。
//已有有效记录时直接返回true，不擦写；仅EMPTY时验证App A并向区1写入序号1的记录。
//记录损坏或冲突时拒绝覆盖；写入后重新加载确认。main仅在EMPTY分支调用。
bool mps_boot_record_initialize(const mps_image_info_t *app_a_info);

#endif
