#include "mps_retain.h"

#include <stddef.h>

//STM32任务级短临界区；允许嵌套消息池临界区，PC/Linux保留原有并发约定。
#ifdef MPS_RETAIN_FREERTOS
#include "FreeRTOS.h"
#include "task.h"
#define MPS_RETAIN_ENTER_CRITICAL() taskENTER_CRITICAL()
#define MPS_RETAIN_EXIT_CRITICAL() taskEXIT_CRITICAL()
#else
#define MPS_RETAIN_ENTER_CRITICAL() do { } while (0)
#define MPS_RETAIN_EXIT_CRITICAL() do { } while (0)
#endif

void mps_retain_init(mps_retain_t *retain)
{
  if (retain == NULL) return;

  for (uint16_t i = 0; i < MPS_RETAIN_CAPACITY; i++)
    retain->entries[i].occupied = false;
}

//完整保护表项查找、引用操作和更新，成功时Retain持有一个引用。
bool mps_retain_set(mps_retain_t *retain, mps_message_pool_t *pool, uint16_t topic_id, mps_message_handle_t handle)
{
  mps_retain_entry_t *entry = NULL; //找到的旧表项或第一个空表项

  if (retain == NULL || pool == NULL || topic_id == 0) return false;

  MPS_RETAIN_ENTER_CRITICAL();

  for (uint16_t i = 0; i < MPS_RETAIN_CAPACITY; i++)
  {
    if (retain->entries[i].occupied &&
        retain->entries[i].topic_id == topic_id)
    {
      entry = &retain->entries[i];
      break;
    }
  }

  if (entry == NULL)
  {
    for (uint16_t i = 0; i < MPS_RETAIN_CAPACITY; i++)
    {
      if (!retain->entries[i].occupied)
      {
        entry = &retain->entries[i];
        break;
      }
    }
  }

  if (entry == NULL || !mps_message_pool_retain(pool, handle))
  {
    MPS_RETAIN_EXIT_CRITICAL();
    return false;
  }

  if (entry->occupied)
  {
    if (!mps_message_pool_release(pool, entry->handle))
    {
      //替换失败时撤销刚取得的新引用，保留原表项。
      mps_message_pool_release(pool, handle);
      MPS_RETAIN_EXIT_CRITICAL();
      return false;
    }
  }

  entry->topic_id = topic_id;
  entry->handle = handle;
  entry->occupied = true;

  MPS_RETAIN_EXIT_CRITICAL();
  return true;
}

//完整保护查找和加引用，避免句柄在交给调用者前被另一任务替换释放。
bool mps_retain_get(const mps_retain_t *retain, mps_message_pool_t *pool, uint16_t topic_id, mps_message_handle_t *out_handle)
{
  if (retain == NULL || pool == NULL || out_handle == NULL) return false;

  MPS_RETAIN_ENTER_CRITICAL();

  for (uint16_t i = 0; i < MPS_RETAIN_CAPACITY; i++)
  {
    if (retain->entries[i].occupied &&
        retain->entries[i].topic_id == topic_id)
    {
      if (!mps_message_pool_retain(pool, retain->entries[i].handle))
      {
        MPS_RETAIN_EXIT_CRITICAL();
        return false;
      }

      *out_handle = retain->entries[i].handle;
      MPS_RETAIN_EXIT_CRITICAL();
      return true;
    }
  }

  MPS_RETAIN_EXIT_CRITICAL();
  return false;
}
