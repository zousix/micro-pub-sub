#include "mps_qos_queue.h"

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

//将高、中、低三条队列全部初始化为空。
void mps_qos_queue_init(mps_qos_queue_t *queue)
{
  if (queue == NULL) return;

  mps_queue_init(&queue->high);
  mps_queue_init(&queue->medium);
  mps_queue_init(&queue->low);
  queue->low_dropped_count = 0;
}

//按Topic优先级入队；Low队列拒绝时，在同一临界区内记录丢弃计数。
bool mps_qos_queue_push(mps_qos_queue_t *queue, mps_topic_priority_t priority, mps_message_handle_t handle)
{
  bool pushed = false; //是否成功移交消息句柄

  if (queue == NULL) return false;

  MPS_QUEUE_ENTER_CRITICAL();

  if (priority == MPS_TOPIC_PRIORITY_HIGH)
  {
    pushed = mps_queue_push(&queue->high, handle);
  }
  else if (priority == MPS_TOPIC_PRIORITY_MEDIUM)
  {
    pushed = mps_queue_push(&queue->medium, handle);
  }
  else if (priority == MPS_TOPIC_PRIORITY_LOW)
  {
    pushed = mps_queue_push(&queue->low, handle);
    if (!pushed)
    {
      queue->low_dropped_count++;
    }
  }

  MPS_QUEUE_EXIT_CRITICAL();
  return pushed;
}

//完整保护High、Medium、Low选择过程；内部普通队列的临界区允许嵌套。
bool mps_qos_queue_pop(mps_qos_queue_t *queue, mps_message_handle_t *out_handle)
{
  bool popped; //是否成功取得消息句柄

  if (queue == NULL || out_handle == NULL) return false;

  MPS_QUEUE_ENTER_CRITICAL();

  popped = mps_queue_pop(&queue->high, out_handle);
  if (!popped)
  {
    popped = mps_queue_pop(&queue->medium, out_handle);
  }
  if (!popped)
  {
    popped = mps_queue_pop(&queue->low, out_handle);
  }

  MPS_QUEUE_EXIT_CRITICAL();
  return popped;
}
