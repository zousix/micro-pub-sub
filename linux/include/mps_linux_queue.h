#ifndef MPS_LINUX_QUEUE_H
#define MPS_LINUX_QUEUE_H

#include "mps_queue.h"

#include <pthread.h>
#include <stdbool.h>

typedef struct
{
  mps_queue_t queue;        //保存跨线程移交的消息句柄
  pthread_mutex_t mutex;    //保护queue和stopped状态
  pthread_cond_t not_empty; //队列由空变为非空时通知消费者
  bool stopped;             //true表示不再继续等待新消息
} mps_linux_queue_t;        //Linux线程安全的固定容量句柄队列

//初始化内部环形队列、互斥锁和条件变量。
int mps_linux_queue_init(mps_linux_queue_t *queue);

//尝试将唯一引用移交给队列；队满或已停止时立即失败。
int mps_linux_queue_try_push(mps_linux_queue_t *queue, mps_message_handle_t handle);

//等待并取出一个句柄；成功后唯一引用移交给调用者。
int mps_linux_queue_pop(mps_linux_queue_t *queue, mps_message_handle_t *out_handle);

//尝试出队；空队列返回EAGAIN，停止且排空返回ECANCELED，不等待新消息。
//成功时引用移交给调用者，失败时不修改out_handle。
int mps_linux_queue_try_pop(mps_linux_queue_t *queue, mps_message_handle_t *out_handle);

//停止后续等待并唤醒所有阻塞的消费者，不释放队列内消息。
void mps_linux_queue_stop(mps_linux_queue_t *queue);

//在线程已退出且队列已清空后销毁同步对象。
void mps_linux_queue_destroy(mps_linux_queue_t *queue);

#endif
