#ifndef MPS_ROUTER_H
#define MPS_ROUTER_H

#include "mps_message_pool.h"
#include "mps_frame.h"
#include "mps_qos_queue.h"
#include "mps_queue.h"
#include "mps_retain.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct
{
  mps_message_pool_t *pool;   //Router使用的共享静态消息池
  mps_queue_t rx_queue;       //Transport移交给Router的接收消息
  mps_queue_t control_queue;  //等待Control处理的control/led消息
  mps_queue_t ota_queue;      //等待处理的OTA消息句柄，正文保留在消息池中
  mps_message_handle_t pending_control; //Router保留的待移交Control命令引用
  bool pending_control_ready; //是否持有待移交命令，仅由Router任务维护
  mps_message_handle_t pending_ota; //OTA队满时由Router保留的消息引用
  bool pending_ota_ready; //是否有等待重试入队的OTA消息，仅由Router任务维护
  mps_qos_queue_t tx_queue;   //等待Transport发送的本端发布消息
  mps_retain_t retain;        //STM32发布Topic的最新保留消息
} mps_router_t;               //STM32的Router运行上下文

//绑定消息池并初始化全部队列和Retain表。
void mps_router_init(mps_router_t *router, mps_message_pool_t *pool);

//接收Transport移交的唯一引用；成功后调用者不再使用该引用。
bool mps_router_enqueue_received(mps_router_t *router, mps_message_handle_t handle);

//先重试待移交的Control或OTA消息，否则处理一条接收消息；队满时保留引用并返回。
void mps_router_process(mps_router_t *router);

//取出一条control/led消息，成功时唯一引用移交给Control。
bool mps_router_take_control(mps_router_t *router, mps_message_handle_t *out_handle);

//取出并解码一条OTA消息；失败不修改输出，解码失败时释放取出的引用。
//成功时唯一引用交给调用者；out_view指向原消息块，处理完成后须释放out_handle。
//只取出和解码，不分派业务或操作Flash；尚未接入任务调用。
bool mps_router_take_ota(mps_router_t *router, mps_message_handle_t *out_handle, mps_frame_view_t *out_view);

//链路重建时丢弃旧接收队列和待移交引用；发送队列及Retain不变，不在Flash操作中调用。
void mps_router_clear_received(mps_router_t *router);

//编码并发布STM32到Linux的Topic，成功时消息进入QoS发送队列。
bool mps_router_publish(mps_router_t *router, uint16_t topic_id, const uint8_t *payload, uint16_t payload_length);

//把Retain保存的最后状态重新移交发送队列；没有保存值时也视为无需回放并返回true。
//发送队列暂时无法接收时返回false，调用者保留“尚未回放”状态并在后续重试。
bool mps_router_replay_retained(mps_router_t *router, uint16_t topic_id);

//按High、Medium、Low顺序取出一条待发送消息，唯一引用移交给Transport。
bool mps_router_take_tx(mps_router_t *router, mps_message_handle_t *out_handle);

#endif
