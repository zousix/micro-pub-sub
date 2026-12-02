#ifndef MPS_LINUX_APP_H
#define MPS_LINUX_APP_H

#include "mps_linux_context.h"

//线程入口参数均指向同一个已初始化且在线程退出前持续有效的上下文。

//发布一次control/led=1后，持续接收application_queue并显示state/led实际状态。
//发布队列满时保留命令引用并重试；停止或其他错误时释放未入队引用。
//发布和接收队列须已初始化；接收队列停止且排空或出错时结束线程。
void *mps_linux_application_thread_main(void *argument);

//轮流处理publish_queue和router_rx_queue，调用Router模块完成校验和移交。
//发送队列满时保留发布引用，不消费后续发布消息，仍处理反向接收。
//两条输入队列均停止且排空，或出队/休眠发生错误时结束线程，并释放未入队引用。
void *mps_linux_router_thread_main(void *argument);

//启动前须已打开链路并初始化发送队列、Router接收队列和消息池。
//持续交换以发送消息、收ACK和推进重传；停止且待发消息确认排空后退出。
//反向新帧复制到消息池并移交Router；资源不足时保留接收缓冲区重试。
//接收引用成功入Router队列后才提交ACK；当前事务错误时报告并退出，恢复留待接入。
//运行期间独占SPI、GPIO和Transport，设备由上层在线程退出后关闭。
void *mps_linux_spi_thread_main(void *argument);

#endif
