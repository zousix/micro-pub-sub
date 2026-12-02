#ifndef MPS_OTA_RECEIVER_H
#define MPS_OTA_RECEIVER_H

#include "mps_ota.h"
#include "mps_router.h"

//OTA接收分派：每次最多取出一条消息，回复Ready/Receiving/Success/Canceled/Failed。
//由Transport任务在SPI空闲、DMA结束且独占Flash的窗口调用。
//ota须指向持续保留的同一份会话；data处理要求备用槽已擦除，运行地址由本机取得。
//取出消息后，本函数负责在正文使用结束时释放引用；start会建立会话并调用备用槽擦除。
//有待发状态时先重试，本轮不取新消息；成功入队后清除status_pending。
//true表示状态已入队，不表示已收到ACK；发送入口负责在本次Success确认且事务结束后复位。
//无消息或状态发布未成功时返回false；返回true不表示业务成功，Failed也可能成功入队。
bool mps_ota_receiver_process(mps_router_t *router, mps_ota_context_t *ota, uint32_t running_address);

//仅由Transport任务调用；空闲数据接收超时30秒后结束RAM会话，不擦写Flash。
void mps_ota_receiver_expire(mps_router_t *router, mps_ota_context_t *ota);

//新链路会话建立后丢弃旧接收引用，取消未完成接收；已提交升级则重发Success。
void mps_ota_receiver_reset_link(mps_router_t *router, mps_ota_context_t *ota);

#endif
