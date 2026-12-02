#ifndef MPS_LINUX_QOS_QUEUE_H
#define MPS_LINUX_QOS_QUEUE_H

#include "mps_qos_queue.h"

#include <pthread.h>
#include <stdbool.h>

typedef struct
{
  mps_qos_queue_t queue;   //保存High、Medium和Low三级发送句柄
  pthread_mutex_t mutex;   //保护三条队列、丢弃统计和stopped状态
  pthread_cond_t not_empty;//任一优先级队列非空时通知消费者
  bool stopped;            //true表示不再继续等待新消息
} mps_linux_qos_queue_t;   //Linux线程安全的三级QoS发送队列

//初始化三级队列、互斥锁和条件变量。
int mps_linux_qos_queue_init(mps_linux_qos_queue_t *queue);

//按Topic优先级尝试移交唯一引用；对应队列满或已停止时立即失败。
int mps_linux_qos_queue_try_push(mps_linux_qos_queue_t *queue, mps_topic_priority_t priority, mps_message_handle_t handle);

//按High、Medium、Low顺序等待并取出一个句柄。
int mps_linux_qos_queue_pop(mps_linux_qos_queue_t *queue, mps_message_handle_t *out_handle);

//按优先级尝试出队；空队列返回EAGAIN，停止且排空返回ECANCELED。
//成功时引用移交给调用者，失败时不修改out_handle；不等待新消息。
int mps_linux_qos_queue_try_pop(mps_linux_qos_queue_t *queue, mps_message_handle_t *out_handle);

//停止后续等待并唤醒所有阻塞的消费者，不释放队列内消息。
void mps_linux_qos_queue_stop(mps_linux_qos_queue_t *queue);

//在线程已退出且三条队列均已清空后销毁同步对象。
void mps_linux_qos_queue_destroy(mps_linux_qos_queue_t *queue);

#endif
