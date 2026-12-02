#ifndef MPS_LINUX_SPI_MESSAGE_H
#define MPS_LINUX_SPI_MESSAGE_H

#include "mps_linux_context.h"

//context及输出地址必须有效，handle由调用者持有且对应消息未被共享修改。
//取得帧地址、长度和QoS；本函数不接管引用，调用者负责后续释放。
//输出帧指针仅在handle引用有效期内使用。
bool mps_linux_spi_prepare_tx_frame(mps_linux_context_t *context, mps_message_handle_t handle, uint8_t **out_frame, uint16_t *out_length, bool *out_reliable);

//context的消息池和接收队列须已初始化，payload_rx须包含rx_length字节有效帧。
//成功时新申请引用已移交router_rx_queue；失败时回滚新引用并设置errno。
//不推进ACK；调用者成功后提交Transport接收状态，失败时保留原接收缓冲区。
bool mps_linux_spi_handoff_received_frame(mps_linux_context_t *context, uint16_t rx_length);

#endif
