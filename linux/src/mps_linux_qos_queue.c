#include "mps_linux_qos_queue.h"

#include <errno.h>
#include <stddef.h>

//只在已持有queue->mutex时检查三条队列是否全部为空。
static bool mps_linux_qos_queue_empty(const mps_linux_qos_queue_t *queue)
{
  return queue->queue.high.count == 0 &&
         queue->queue.medium.count == 0 &&
         queue->queue.low.count == 0;
}

//建立空的三级QoS队列和跨线程同步对象。
int mps_linux_qos_queue_init(mps_linux_qos_queue_t *queue)
{
  int result; //pthread初始化函数返回的错误码

  if (queue == NULL)
  {
    errno = EINVAL;
    return -1;
  }

  result = pthread_mutex_init(&queue->mutex, NULL);
  if (result != 0)
  {
    errno = result;
    return -1;
  }

  result = pthread_cond_init(&queue->not_empty, NULL);
  if (result != 0)
  {
    (void)pthread_mutex_destroy(&queue->mutex);
    errno = result;
    return -1;
  }

  mps_qos_queue_init(&queue->queue);
  queue->stopped = false;
  return 0;
}

//按Topic优先级尝试将一个消息句柄移交给对应队列。
int mps_linux_qos_queue_try_push(mps_linux_qos_queue_t *queue, mps_topic_priority_t priority, mps_message_handle_t handle)
{
  int result; //pthread加锁函数返回的错误码

  if (queue == NULL ||
      (priority != MPS_TOPIC_PRIORITY_HIGH &&
       priority != MPS_TOPIC_PRIORITY_MEDIUM &&
       priority != MPS_TOPIC_PRIORITY_LOW))
  {
    errno = EINVAL;
    return -1;
  }

  result = pthread_mutex_lock(&queue->mutex);
  if (result != 0)
  {
    errno = result;
    return -1;
  }

  if (queue->stopped)
  {
    (void)pthread_mutex_unlock(&queue->mutex);
    errno = ECANCELED;
    return -1;
  }

  if (!mps_qos_queue_push(&queue->queue, priority, handle))
  {
    (void)pthread_mutex_unlock(&queue->mutex);
    errno = EAGAIN;
    return -1;
  }

  //入队成功后句柄引用归QoS队列所有，通知一个等待消费者。
  (void)pthread_cond_signal(&queue->not_empty);
  (void)pthread_mutex_unlock(&queue->mutex);
  return 0;
}

//等待并按High、Medium、Low顺序取出一个消息句柄。
int mps_linux_qos_queue_pop(mps_linux_qos_queue_t *queue, mps_message_handle_t *out_handle)
{
  int result; //pthread同步函数返回的错误码

  if (queue == NULL || out_handle == NULL)
  {
    errno = EINVAL;
    return -1;
  }

  result = pthread_mutex_lock(&queue->mutex);
  if (result != 0)
  {
    errno = result;
    return -1;
  }

  //三条队列全空时释放mutex并休眠，醒来后持锁重新检查。
  while (mps_linux_qos_queue_empty(queue) && !queue->stopped)
  {
    result = pthread_cond_wait(&queue->not_empty, &queue->mutex);
    if (result != 0)
    {
      (void)pthread_mutex_unlock(&queue->mutex);
      errno = result;
      return -1;
    }
  }

  if (mps_linux_qos_queue_empty(queue))
  {
    (void)pthread_mutex_unlock(&queue->mutex);
    errno = ECANCELED;
    return -1;
  }

  if (!mps_qos_queue_pop(&queue->queue, out_handle))
  {
    (void)pthread_mutex_unlock(&queue->mutex);
    errno = EIO;
    return -1;
  }

  //出队成功后句柄引用归SPI Thread等调用者所有。
  (void)pthread_mutex_unlock(&queue->mutex);
  return 0;
}

//按优先级尝试出队，队列为空时立即返回，不等待新消息。
int mps_linux_qos_queue_try_pop(mps_linux_qos_queue_t *queue, mps_message_handle_t *out_handle)
{
  int result;      //pthread加锁结果
  int empty_errno; //空队列时返回的错误原因

  if (queue == NULL || out_handle == NULL)
  {
    errno = EINVAL;
    return -1;
  }

  result = pthread_mutex_lock(&queue->mutex);
  if (result != 0)
  {
    errno = result;
    return -1;
  }

  //在锁内读取队列和停止状态，区分暂时无消息和停止后排空。
  if (mps_linux_qos_queue_empty(queue))
  {
    empty_errno = queue->stopped ? ECANCELED : EAGAIN;
    (void)pthread_mutex_unlock(&queue->mutex);
    errno = empty_errno;
    return -1;
  }

  if (!mps_qos_queue_pop(&queue->queue, out_handle))
  {
    (void)pthread_mutex_unlock(&queue->mutex);
    errno = EIO;
    return -1;
  }

  //出队成功后引用移交给调用者，ref_count不变。
  (void)pthread_mutex_unlock(&queue->mutex);
  return 0;
}

//停止后续等待并唤醒所有阻塞中的消费者。
void mps_linux_qos_queue_stop(mps_linux_qos_queue_t *queue)
{
  if (queue == NULL) return;
  if (pthread_mutex_lock(&queue->mutex) != 0) return;

  queue->stopped = true;
  (void)pthread_cond_broadcast(&queue->not_empty);
  (void)pthread_mutex_unlock(&queue->mutex);
}

//在所有使用线程退出后销毁QoS队列的同步对象。
void mps_linux_qos_queue_destroy(mps_linux_qos_queue_t *queue)
{
  if (queue == NULL) return;

  (void)pthread_cond_destroy(&queue->not_empty);
  (void)pthread_mutex_destroy(&queue->mutex);
}
