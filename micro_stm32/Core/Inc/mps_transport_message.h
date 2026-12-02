#ifndef MPS_TRANSPORT_MESSAGE_H
#define MPS_TRANSPORT_MESSAGE_H

#include "mps_transport.h"
#include "mps_router.h"
#include "mps_ota.h"

//使用router->pool保存接收帧；池或队列满时保留Transport接收状态等待重试。
void mps_transport_handoff_received(mps_transport_t *transport, mps_router_t *router);

//空闲且无待确认帧时取下一条消息；接受副本后释放发送引用，拒绝时尝试重新入队。
//ota用于识别本次Success；匹配ACK后在SPI事务结束、CLAIM释放时复位。
void mps_transport_handoff_tx(mps_transport_t *transport, mps_router_t *router, const mps_ota_context_t *ota);

#endif
