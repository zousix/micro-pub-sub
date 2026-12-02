#include "mps_linux_message_pool.h"

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>

//建立空的公共消息池和跨线程互斥锁。
int mps_linux_message_pool_init(mps_linux_message_pool_t *pool)
{
  int result; //pthread初始化函数返回的错误码

  if (pool == NULL)
  {
    errno = EINVAL;
    return -1;
  }

  result = pthread_mutex_init(&pool->mutex, NULL);
  if (result != 0)
  {
    errno = result;
    return -1;
  }

  mps_message_pool_init(&pool->pool);
  return 0;
}

//在锁内申请唯一消息块并建立第一份使用权。
int mps_linux_message_pool_allocate(mps_linux_message_pool_t *pool, mps_message_handle_t *out_handle)
{
  int result;    //pthread加锁函数返回的错误码
  bool allocated; //公共消息池的分配结果

  if (pool == NULL || out_handle == NULL)
  {
    errno = EINVAL;
    return -1;
  }

  result = pthread_mutex_lock(&pool->mutex);
  if (result != 0)
  {
    errno = result;
    return -1;
  }

  allocated = mps_message_pool_allocate(&pool->pool, out_handle);
  (void)pthread_mutex_unlock(&pool->mutex);

  if (!allocated)
  {
    errno = ENOSPC;
    return -1;
  }

  return 0;
}

//在锁内为有效句柄新增一份使用权。
int mps_linux_message_pool_retain(mps_linux_message_pool_t *pool, mps_message_handle_t handle)
{
  int result;   //pthread加锁函数返回的错误码
  bool retained; //公共消息池的retain结果

  if (pool == NULL)
  {
    errno = EINVAL;
    return -1;
  }

  result = pthread_mutex_lock(&pool->mutex);
  if (result != 0)
  {
    errno = result;
    return -1;
  }

  retained = mps_message_pool_retain(&pool->pool, handle);
  (void)pthread_mutex_unlock(&pool->mutex);

  if (!retained)
  {
    errno = EINVAL;
    return -1;
  }

  return 0;
}

//在锁内结束一份使用权，最后一份引用释放时回收消息块。
int mps_linux_message_pool_release(mps_linux_message_pool_t *pool, mps_message_handle_t handle)
{
  int result;   //pthread加锁函数返回的错误码
  bool released; //公共消息池的release结果

  if (pool == NULL)
  {
    errno = EINVAL;
    return -1;
  }

  result = pthread_mutex_lock(&pool->mutex);
  if (result != 0)
  {
    errno = result;
    return -1;
  }

  released = mps_message_pool_release(&pool->pool, handle);
  (void)pthread_mutex_unlock(&pool->mutex);

  if (!released)
  {
    errno = EINVAL;
    return -1;
  }

  return 0;
}

//在所有使用线程退出且消息引用清空后销毁互斥锁。
void mps_linux_message_pool_destroy(mps_linux_message_pool_t *pool)
{
  if (pool == NULL) return;

  (void)pthread_mutex_destroy(&pool->mutex);
}
