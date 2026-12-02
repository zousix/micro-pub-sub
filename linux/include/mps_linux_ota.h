#ifndef MPS_LINUX_OTA_H
#define MPS_LINUX_OTA_H

#include "mps_linux_context.h"
#include "mps_ota.h"

#include <stdio.h>

//读取已打开bin的完整正文，取得8字节～128 KiB的文件大小及整份CRC32。
//临时分配Linux内存，返回前释放；成功后文件位置回到开头，并更新两个输出。
//失败不修改输出，文件位置可能改变；调用者独占文件并负责关闭，发送期间不得修改文件。
bool mps_linux_ota_file_info(FILE *firmware, uint32_t *out_size, uint32_t *out_crc32);

//发送流程的起始阶段：读取文件信息、发布start、等Ready、发布偏移0的第一块。
//仅由Application线程调用；Router和SPI线程须已运行，文件由调用者独占并负责关闭。
//成功输出本次start及第一块应确认的累计字节数，不表示第一块已写入或整次升级完成。
//成功后须先等待expected_received确认，才能推进偏移；失败不修改输出，但请求可能已发出。
//尚未接入Application；编号和版本由入口提供，不写死示例值，不自动重发start。
bool mps_linux_ota_begin_file(mps_linux_context_t *context, FILE *firmware, uint32_t session_id, uint32_t image_version, mps_ota_start_t *out_start, uint32_t *out_expected_received);

//完整发送流程：begin_file、逐块等待写入确认、发布end、等待最终Success。
//仅由Application线程调用，Router和SPI线程须已运行；文件独占且内容稳定，由调用者关闭。
//接收阶段未知中断或用户退出先尝试cancel并等Canceled；明确Failed不重复取消，原始错误保留。
//end已经发起后不撤销启动决定，不重发start或擅自关闭链路；超时的远端结果仍需确认。
//成功仅表示收到Success，调用者仍须保持SPI线程发送其ACK，不代表新App已启动确认。
//由Application入口调用；main等终态ACK完成后退出，SPI握手超时在打开OTA链路时配置。
bool mps_linux_ota_send_file(mps_linux_context_t *context, FILE *firmware, uint32_t session_id, uint32_t image_version);

//将升级信息编码为16字节Payload并发布ota/start；大小和CRC须对应实际发送的bin。
//检查本地参数，不代替STM32的版本策略；队满时等待，失败释放未移交的消息引用。
//true仅表示进入publish_queue；外层仍须等待匹配本次编号的Ready后再发送正文。
bool mps_linux_ota_publish_start(mps_linux_context_t *context, const mps_ota_start_t *start);

//start入队后，仅由Application线程调用，独占application_queue消费，最多等待5秒。
//只接受本次编号的合法Ready；匹配的Failed报告错误并以EIO失败，超时为ETIMEDOUT。
//等待期间非匹配消息释放并忽略；取得的每条消息都结束引用，不与原Application循环并行消费。
//成功后外层才可发送第一块正文；本函数不调整SPI握手超时。
bool mps_linux_ota_wait_ready(mps_linux_context_t *context, const mps_ota_start_t *start);

//发布一块后由Application独占接收队列，最多等5秒，要求本次Receiving累计字节数精确匹配。
//成功只确认该块已写入，不能替代end后的Success；外层成功后才推进offset。
//匹配的Failed以EIO返回，超时ETIMEDOUT，停止ECANCELED；所有取出消息均释放。
//与wait_ready相同，期间非匹配消息忽略，不与原Application接收循环并行消费。
bool mps_linux_ota_wait_progress(mps_linux_context_t *context, const mps_ota_start_t *start, uint32_t expected_received);

//仅在全部正文写入确认后发布ota/end；true只表示入队，不代表最终校验成功。
bool mps_linux_ota_publish_end(mps_linux_context_t *context, uint32_t session_id);

//end入队后由Application独占接收队列，最多等5秒，匹配本次Success及完整固件字节数。
//Failed为EIO、超时ETIMEDOUT、停止ECANCELED；非匹配消息释放并忽略。
//成功表示完整校验和待试运行记录保存完成，不代表新App已启动确认。
//返回后仍须让SPI线程发出Success的链路ACK，不能立即停线程或关闭链路。
bool mps_linux_ota_wait_success(mps_linux_context_t *context, const mps_ota_start_t *start);

//打包并发布一个ota/data块；队满时保留引用等待，失败释放尚未移交的引用。
//true只表示成功进入publish_queue，不表示已发送、收到ACK或写入STM32 Flash。
//外层须先等待Ready，并根据ota/status协调数据发送；本函数不直接操作SPI。
bool mps_linux_ota_publish_data(mps_linux_context_t *context, uint32_t session_id, uint32_t offset, const uint8_t *data, uint16_t data_length);

//从已打开的bin文件指定偏移读取一块，最多248字节，再发布；成功时输出本块长度。
//文件由调用者独占并负责关闭，start须对应此文件；本函数会移动文件位置，但不关闭文件。
//失败不修改out_length；读取或发布失败后可用同一offset重试，不自动推进偏移。
//成功仍只表示入队；只有后续收到正确OTA进度，外层才可读取并发送下一块。
bool mps_linux_ota_publish_file_chunk(mps_linux_context_t *context, FILE *firmware, const mps_ota_start_t *start, uint32_t offset, uint16_t *out_length);

//发布ota/cancel，编号须与要取消的升级相同；true仅表示入队，取消结果以Canceled状态为准。
//调用者须先停止继续发布该会话的data/end；队满时等待，停止或失败时释放未移交引用。
bool mps_linux_ota_publish_cancel(mps_linux_context_t *context, uint32_t session_id);

#endif
