#include "mps_qos_queue.h"

#include <stdio.h>

static mps_message_handle_t make_handle(uint16_t index)
{
  mps_message_handle_t handle = {index, 1U};
  return handle;
}

static int test_priority_order(void)
{
  mps_qos_queue_t queue;
  mps_message_handle_t out;

  mps_qos_queue_init(&queue);
  if (!mps_qos_queue_push(&queue, MPS_TOPIC_PRIORITY_LOW,
                          make_handle(1U))) return 1;
  if (!mps_qos_queue_push(&queue, MPS_TOPIC_PRIORITY_HIGH,
                          make_handle(2U))) return 1;
  if (!mps_qos_queue_push(&queue, MPS_TOPIC_PRIORITY_MEDIUM,
                          make_handle(3U))) return 1;

  if (!mps_qos_queue_pop(&queue, &out) || out.index != 2U) return 1;
  if (!mps_qos_queue_pop(&queue, &out) || out.index != 3U) return 1;
  if (!mps_qos_queue_pop(&queue, &out) || out.index != 1U) return 1;

  return 0;
}

static int test_same_priority_fifo(void)
{
  mps_qos_queue_t queue;
  mps_message_handle_t out;

  mps_qos_queue_init(&queue);
  if (!mps_qos_queue_push(&queue, MPS_TOPIC_PRIORITY_HIGH,
                          make_handle(4U))) return 1;
  if (!mps_qos_queue_push(&queue, MPS_TOPIC_PRIORITY_HIGH,
                          make_handle(5U))) return 1;
  if (!mps_qos_queue_pop(&queue, &out) || out.index != 4U) return 1;
  if (!mps_qos_queue_pop(&queue, &out) || out.index != 5U) return 1;

  return 0;
}

static int test_invalid_and_empty(void)
{
  mps_qos_queue_t queue;
  mps_message_handle_t handle = make_handle(1U);

  mps_qos_queue_init(&queue);
  if (mps_qos_queue_pop(&queue, &handle)) return 1;
  if (mps_qos_queue_pop(NULL, &handle)) return 1;
  if (mps_qos_queue_pop(&queue, NULL)) return 1;
  if (mps_qos_queue_push(NULL, MPS_TOPIC_PRIORITY_HIGH, handle)) return 1;
  if (mps_qos_queue_push(&queue, (mps_topic_priority_t)99, handle)) return 1;

  return 0;
}

static int test_full_queue_policy(void)
{
  mps_qos_queue_t queue;

  mps_qos_queue_init(&queue);
  for (uint16_t i = 0U; i < MPS_QUEUE_CAPACITY; i++)
  {
    if (!mps_qos_queue_push(&queue, MPS_TOPIC_PRIORITY_LOW,
                            make_handle(i))) return 1;
  }
  if (mps_qos_queue_push(&queue, MPS_TOPIC_PRIORITY_LOW,
                         make_handle(9U))) return 1;
  if (queue.low_dropped_count != 1U) return 1;

  for (uint16_t i = 0U; i < MPS_QUEUE_CAPACITY; i++)
  {
    if (!mps_qos_queue_push(&queue, MPS_TOPIC_PRIORITY_HIGH,
                            make_handle(i))) return 1;
  }
  if (mps_qos_queue_push(&queue, MPS_TOPIC_PRIORITY_HIGH,
                         make_handle(9U))) return 1;
  if (queue.low_dropped_count != 1U) return 1;

  return 0;
}

int main(void)
{
  int failures = 0;

  failures += test_priority_order();
  failures += test_same_priority_fifo();
  failures += test_invalid_and_empty();
  failures += test_full_queue_policy();

  if (failures != 0)
  {
    fprintf(stderr, "%d QoS queue test(s) failed.\n", failures);
    return 1;
  }

  puts("All QoS queue tests passed.");
  return 0;
}
