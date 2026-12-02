#include "mps_queue.h"

#include <stddef.h>

//STM32任务级短临界区；PC和Linux保持原有平台并发约定。
#ifdef MPS_QUEUE_FREERTOS
#include "FreeRTOS.h"
#include "task.h"
#define MPS_QUEUE_ENTER_CRITICAL() taskENTER_CRITICAL()
#define MPS_QUEUE_EXIT_CRITICAL() taskEXIT_CRITICAL()
#else
#define MPS_QUEUE_ENTER_CRITICAL() do { } while (0)
#define MPS_QUEUE_EXIT_CRITICAL() do { } while (0)
#endif

void mps_queue_init(mps_queue_t *queue)
{
  if (queue == NULL) return;

  queue->count = 0;
  queue->peak_count = 0;
  queue->head = 0;
  queue->tail = 0;
}

//检查容量、写入句柄和更新队尾必须作为一次完整操作。
bool mps_queue_push(mps_queue_t *queue, mps_message_handle_t handle)
{
  if (queue == NULL) return false;

  MPS_QUEUE_ENTER_CRITICAL();

  if (queue->count == MPS_QUEUE_CAPACITY)
  {
    MPS_QUEUE_EXIT_CRITICAL();
    return false;
  }

  queue->items[queue->tail] = handle;
  queue->count++;
  if (queue->count > queue->peak_count)
  {
    queue->peak_count = queue->count;
  }
  queue->tail = (queue->tail + 1) % MPS_QUEUE_CAPACITY;

  MPS_QUEUE_EXIT_CRITICAL();
  return true;
}

//检查是否为空、取出句柄和更新队头必须作为一次完整操作。
bool mps_queue_pop(mps_queue_t *queue, mps_message_handle_t *out_handle)
{
  if (queue == NULL || out_handle == NULL) return false;

  MPS_QUEUE_ENTER_CRITICAL();

  if (queue->count == 0)
  {
    MPS_QUEUE_EXIT_CRITICAL();
    return false;
  }

  *out_handle = queue->items[queue->head];
  queue->head = (queue->head + 1) % MPS_QUEUE_CAPACITY;
  queue->count--;

  MPS_QUEUE_EXIT_CRITICAL();
  return true;
}
