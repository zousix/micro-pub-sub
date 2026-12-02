#ifndef MPS_OTA_FLASH_H
#define MPS_OTA_FLASH_H

#include "mps_ota.h"

//会话开始后、接收正文前调用一次；运行A只允许擦Sector 6，运行B只允许擦Sector 5。
//须先完成HAL初始化，并在SPI空闲、DMA事务结束且独占Flash操作的窗口调用。
//上层须确保当前App已确认且无未结束试运行；非法参数直接退出，不擦当前运行槽。
//按当前约定直接调用HAL，不检查或报告擦除结果，不修改会话进度，也不发送Ready。
void mps_ota_flash_prepare(const mps_ota_context_t *ota, uint32_t running_address);

//目标槽须已擦除，并在SPI空闲、DMA结束且独占Flash操作的窗口调用。
//正文视图引用须保持有效；检查数据块及备用槽后按字节写入，刷新缓存并读回比较。
//按当前约定不判断HAL返回值；true表示读回一致，不推进received_size或发送状态。
//上层仅在成功后调用mps_ota_data_commit()推进进度。
bool mps_ota_flash_write(const mps_ota_context_t *ota, const mps_ota_data_view_t *view, uint32_t running_address);

//处理一条ota/data Payload：解码、写入并读回比较，成功后才推进会话进度。
//沿用write的Flash安全窗口及已擦除条件；会话须由单一处理者独占。
//payload在整个调用期间须有效，本函数不释放原消息、不回复状态，也不接入Router。
//失败不推进received_size，但Flash可能已经部分写入。
bool mps_ota_flash_receive_data(mps_ota_context_t *ota, const uint8_t *payload, size_t payload_length, uint32_t running_address);

//固件收齐且Flash内容稳定后检查初始栈顶和启动入口；只读取预定App槽。
//不计算CRC、不保存启动记录，也不跳转；返回true只表示基本启动条件合法。
bool mps_ota_flash_vectors_valid(const mps_ota_context_t *ota);

//处理ota/end Payload：检查编号和收齐状态、整份CRC及向量，保存并读回待试运行记录。
//须在任务上下文、HAL时基中断可用、SPI空闲且DMA结束的窗口独占会话及Flash操作。
//上层须保证当前运行App已确认、目标为另一个槽，版本策略已在开始时检查。
//成功后active变为false；不释放原消息、不回复状态、不复位，也尚未接入Router。
//失败不结束RAM会话，但记录写入失败或读回失败时Flash可能已经发生变化。
bool mps_ota_flash_receive_end(mps_ota_context_t *ota, const uint8_t *payload, size_t payload_length);

//仅在完整固件校验通过、待试运行记录保存并读回校验、OTA成功状态发送完成后调用。
//触发系统复位，由Bootloader读取启动记录并决定启动哪个App；本函数不执行上述检查。
void mps_ota_flash_reboot(void);

#endif
