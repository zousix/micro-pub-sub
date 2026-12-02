#include "mps_message_pool.h"

#include <stddef.h>

//仅STM32 FreeRTOS构建启用临界区；PC和Linux继续使用原有平台并发约定。
#ifdef MPS_MESSAGE_POOL_FREERTOS
#include "FreeRTOS.h"
#include "task.h"
#define MPS_POOL_ENTER_CRITICAL() taskENTER_CRITICAL()
#define MPS_POOL_EXIT_CRITICAL() taskEXIT_CRITICAL()
#else
#define MPS_POOL_ENTER_CRITICAL() do { } while (0)
#define MPS_POOL_EXIT_CRITICAL() do { } while (0)
#endif

_Static_assert(sizeof(mps_message_handle_t) == 4U,
               "message handle must remain 4 bytes");
_Static_assert(sizeof(mps_message_block_t) <= 288U,
               "message block exceeds the RAM budget");

//统一校验句柄；成功时返回块地址，不改变引用计数。
static mps_message_block_t *mps_message_pool_resolve(
    mps_message_pool_t *pool,
    mps_message_handle_t handle)
{
  if (handle.index >= MPS_MESSAGE_POOL_CAPACITY)
  {
    return NULL;
  }
  if (pool->blocks[handle.index].in_use == false)
  {
    return NULL;
  }
  if (handle.generation != pool->blocks[handle.index].generation)
  {
    return NULL;
  }
  if (pool->blocks[handle.index].ref_count == 0U)
  {
    return NULL;
  }

  return &pool->blocks[handle.index];
}

void mps_message_pool_init(mps_message_pool_t *pool)
{
  //只重置管理状态；空闲块的 frame 字节无需清零。
  for (uint16_t i = 0U; i < MPS_MESSAGE_POOL_CAPACITY; i++)
  {
    pool->blocks[i].generation = 0U;
    pool->blocks[i].ref_count = 0U;
    pool->blocks[i].frame_length = 0U;
    pool->blocks[i].in_use = false;
  }

  //重新建立该消息池的运行统计基线。
  pool->stats.used_count = 0U;
  pool->stats.peak_used_count = 0U;
  pool->stats.allocation_failure_count = 0U;
  pool->stats.retain_failure_count = 0U;
  pool->stats.release_failure_count = 0U;
}

bool mps_message_pool_allocate(mps_message_pool_t *pool,
                               mps_message_handle_t *out_handle)
{
  MPS_POOL_ENTER_CRITICAL();

  //循环下标 i 遍历固定消息块数组。
  for (uint16_t i = 0U; i < MPS_MESSAGE_POOL_CAPACITY; i++)
  {
    if (pool->blocks[i].in_use == false)
    {
      //开始新生命周期：更新代数并创建第一个使用权。
      pool->blocks[i].generation++;
      //generation=0 仅表示尚未分配，回绕时跳过它。
      if (pool->blocks[i].generation == 0U)
      {
        pool->blocks[i].generation = 1U;
      }
      pool->blocks[i].ref_count = 1U;
      pool->blocks[i].frame_length = 0U;
      pool->blocks[i].in_use = true;
      out_handle->index = i;
      out_handle->generation = pool->blocks[i].generation;

      //只有空闲块变为占用时才更新块统计。
      pool->stats.used_count++;
      if (pool->stats.used_count > pool->stats.peak_used_count)
      {
        pool->stats.peak_used_count = pool->stats.used_count;
      }

      MPS_POOL_EXIT_CRITICAL();
      return true;
    }
  }

  //遍历结束仍无空闲块，记录一次池耗尽。
  pool->stats.allocation_failure_count++;
  MPS_POOL_EXIT_CRITICAL();
  return false;
}

bool mps_message_pool_retain(mps_message_pool_t *pool,
                             mps_message_handle_t handle)
{
  MPS_POOL_ENTER_CRITICAL();

  mps_message_block_t *block = mps_message_pool_resolve(pool, handle); //已校验的消息块

  if (block == NULL)
  {
    pool->stats.retain_failure_count++;
    MPS_POOL_EXIT_CRITICAL();
    return false;
  }
  if (block->ref_count == UINT16_MAX)
  {
    //拒绝溢出，避免引用计数回绕到 0 后被误回收。
    pool->stats.retain_failure_count++;
    MPS_POOL_EXIT_CRITICAL();
    return false;
  }

  block->ref_count++;
  MPS_POOL_EXIT_CRITICAL();
  return true;
}

uint8_t *mps_message_pool_get_frame(mps_message_pool_t *pool,
                                    mps_message_handle_t handle)
{
  MPS_POOL_ENTER_CRITICAL();

  mps_message_block_t *block = mps_message_pool_resolve(pool, handle); //已校验的消息块

  if (block == NULL)
  {
    MPS_POOL_EXIT_CRITICAL();
    return NULL;
  }

  MPS_POOL_EXIT_CRITICAL();
  return block->frame;
}

bool mps_message_pool_set_frame_length(mps_message_pool_t *pool,
                                       mps_message_handle_t handle,
                                       uint16_t frame_length)
{
  MPS_POOL_ENTER_CRITICAL();

  mps_message_block_t *block = mps_message_pool_resolve(pool, handle); //已校验的消息块

  if (block == NULL)
  {
    MPS_POOL_EXIT_CRITICAL();
    return false;
  }
  if (frame_length > MPS_MESSAGE_MAX_FRAME_SIZE)
  {
    MPS_POOL_EXIT_CRITICAL();
    return false;
  }

  block->frame_length = frame_length;
  MPS_POOL_EXIT_CRITICAL();
  return true;
}

bool mps_message_pool_get_frame_length(mps_message_pool_t *pool,
                                       mps_message_handle_t handle,
                                       uint16_t *out_frame_length)
{
  MPS_POOL_ENTER_CRITICAL();

  mps_message_block_t *block; //已校验的消息块

  //输出地址和句柄都有效时才写入调用者变量。
  if (out_frame_length == NULL)
  {
    MPS_POOL_EXIT_CRITICAL();
    return false;
  }

  block = mps_message_pool_resolve(pool, handle);
  if (block == NULL)
  {
    MPS_POOL_EXIT_CRITICAL();
    return false;
  }

  *out_frame_length = block->frame_length;
  MPS_POOL_EXIT_CRITICAL();
  return true;
}

void mps_message_pool_get_stats(const mps_message_pool_t *pool,
                                mps_message_pool_stats_t *out_stats)
{
  MPS_POOL_ENTER_CRITICAL();

  //结构体赋值产生独立快照，调用者无法改写池内统计。
  *out_stats = pool->stats;
  MPS_POOL_EXIT_CRITICAL();
}

bool mps_message_pool_release(mps_message_pool_t *pool,
                              mps_message_handle_t handle)
{
  MPS_POOL_ENTER_CRITICAL();

  mps_message_block_t *block = mps_message_pool_resolve(pool, handle); //已校验的消息块

  if (block == NULL)
  {
    pool->stats.release_failure_count++;
    MPS_POOL_EXIT_CRITICAL();
    return false;
  }

  //每次 release 只结束一个使用权。
  block->ref_count--;
  if (block->ref_count == 0U)
  {
    //只有最后一个使用者离开时才归还消息块。
    block->in_use = false;
    block->frame_length = 0U;
    pool->stats.used_count--;
  }

  MPS_POOL_EXIT_CRITICAL();
  return true;
}
