#ifndef MPS_LINUX_MESSAGE_POOL_H
#define MPS_LINUX_MESSAGE_POOL_H

#include "mps_message_pool.h"

#include <pthread.h>

typedef struct
{
  mps_message_pool_t pool; //保存完整业务帧的公共静态消息池
  pthread_mutex_t mutex;   //保护分配、引用计数和运行统计
} mps_linux_message_pool_t; //Linux线程安全的消息池包装

//初始化公共消息池和互斥锁。
int mps_linux_message_pool_init(mps_linux_message_pool_t *pool);

//申请一个初始引用计数为1的消息块。
int mps_linux_message_pool_allocate(mps_linux_message_pool_t *pool, mps_message_handle_t *out_handle);

//为有效句柄新增一份使用权。
int mps_linux_message_pool_retain(mps_linux_message_pool_t *pool, mps_message_handle_t handle);

//结束一份使用权，最后一份引用释放时回收消息块。
int mps_linux_message_pool_release(mps_linux_message_pool_t *pool, mps_message_handle_t handle);

//在所有线程退出且消息引用清空后销毁互斥锁。
void mps_linux_message_pool_destroy(mps_linux_message_pool_t *pool);

#endif
