#include "mps_linux_queue.h"

#include <errno.h>
#include <stddef.h>

//建立空的环形队列和跨线程同步对象。
int mps_linux_queue_init(mps_linux_queue_t *queue)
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

  mps_queue_init(&queue->queue);
  queue->stopped = false;
  return 0;
}

//尝试将一个消息句柄移交给队列，不等待空位。
int mps_linux_queue_try_push(mps_linux_queue_t *queue, mps_message_handle_t handle)
{
  int result; //pthread加锁函数返回的错误码

  if (queue == NULL)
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

  if (!mps_queue_push(&queue->queue, handle))
  {
    (void)pthread_mutex_unlock(&queue->mutex);
    errno = EAGAIN;
    return -1;
  }

  //入队成功后句柄引用归队列所有，通知一个等待中的消费者。
  (void)pthread_cond_signal(&queue->not_empty);
  (void)pthread_mutex_unlock(&queue->mutex);
  return 0;
}

//等待并取出一个消息句柄，停止后仍先处理已有消息。
int mps_linux_queue_pop(mps_linux_queue_t *queue, mps_message_handle_t *out_handle)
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

  //空队列时释放mutex并休眠；醒来后持锁重新检查真实状态。
  while (queue->queue.count == 0 && !queue->stopped)
  {
    result = pthread_cond_wait(&queue->not_empty, &queue->mutex);
    if (result != 0)
    {
      (void)pthread_mutex_unlock(&queue->mutex);
      errno = result;
      return -1;
    }
  }

  //循环结束后仍无消息，表示队列已停止且已排空。
  if (queue->queue.count == 0)
  {
    (void)pthread_mutex_unlock(&queue->mutex);
    errno = ECANCELED;
    return -1;
  }

  if (!mps_queue_pop(&queue->queue, out_handle))
  {
    (void)pthread_mutex_unlock(&queue->mutex);
    errno = EIO;
    return -1;
  }

  //出队成功后句柄引用归调用者所有。
  (void)pthread_mutex_unlock(&queue->mutex);
  return 0;
}

//尝试取出一个消息句柄，队列为空时立即返回，不等待新消息。
int mps_linux_queue_try_pop(mps_linux_queue_t *queue, mps_message_handle_t *out_handle)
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

  if (queue->queue.count == 0)
  {
    empty_errno = queue->stopped ? ECANCELED : EAGAIN;
    (void)pthread_mutex_unlock(&queue->mutex);
    errno = empty_errno;
    return -1;
  }

  if (!mps_queue_pop(&queue->queue, out_handle))
  {
    (void)pthread_mutex_unlock(&queue->mutex);
    errno = EIO;
    return -1;
  }

  //出队成功后引用归调用者所有，ref_count不变。
  (void)pthread_mutex_unlock(&queue->mutex);
  return 0;
}

//停止后续等待并唤醒所有阻塞中的消费者。
void mps_linux_queue_stop(mps_linux_queue_t *queue)
{
  if (queue == NULL) return;
  if (pthread_mutex_lock(&queue->mutex) != 0) return;

  queue->stopped = true;
  (void)pthread_cond_broadcast(&queue->not_empty);
  (void)pthread_mutex_unlock(&queue->mutex);
}

//在所有使用线程退出后销毁队列的同步对象。
void mps_linux_queue_destroy(mps_linux_queue_t *queue)
{
  if (queue == NULL) return;

  (void)pthread_cond_destroy(&queue->not_empty);
  (void)pthread_mutex_destroy(&queue->mutex);
}
