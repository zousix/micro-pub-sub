#ifndef MPS_LINUX_ROUTER_H
#define MPS_LINUX_ROUTER_H

#include "mps_linux_context.h"

//context必须已初始化；handle是调用者从publish_queue取得的有效引用。
//true表示引用已处理：成功移交，或因校验/停止/错误而释放，调用者不再使用该引用。
//false仅表示发送队列满；调用者仍持有原引用，须保留并重试或在退出时释放。
bool mps_linux_router_route_published(mps_linux_context_t *context, mps_message_handle_t handle);

//context必须已初始化；handle是调用者从router_rx_queue取得的有效引用。
//接管这一份引用，校验成功时移交给application_queue，失败时释放。
//调用返回后，调用者不得再使用或释放传入的这一份引用。
void mps_linux_router_route_received(mps_linux_context_t *context, mps_message_handle_t handle);

#endif
