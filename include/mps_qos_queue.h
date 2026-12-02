#ifndef MPS_QOS_QUEUE_H
#define MPS_QOS_QUEUE_H

#include "mps_queue.h"
#include "mps_topic.h"

typedef struct
{
  mps_queue_t high;          //高优先级消息队列
  mps_queue_t medium;        //中优先级消息队列
  mps_queue_t low;           //低优先级消息队列
  uint32_t low_dropped_count;//低优先级队列满时的丢弃次数
} mps_qos_queue_t;           //三级 QoS 发送队列

//STM32启用MPS_QUEUE_FREERTOS时保护整体优先级选择和丢弃计数，允许嵌套普通队列临界区。
//仅在投入使用前初始化；直接读取队列和统计字段仍需同步，禁止从ISR调用。
//将高、中、低三条队列全部初始化为空。
void mps_qos_queue_init(mps_qos_queue_t *queue);

//按 Topic 优先级将消息句柄放入对应队列。
bool mps_qos_queue_push(mps_qos_queue_t *queue, mps_topic_priority_t priority, mps_message_handle_t handle);

//按高、中、低优先级顺序取出一个消息句柄。
bool mps_qos_queue_pop(mps_qos_queue_t *queue, mps_message_handle_t *out_handle);

#endif
