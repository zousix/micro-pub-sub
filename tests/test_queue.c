#include "mps_queue.h"

#include <stdio.h>

static mps_message_handle_t make_handle(uint16_t index)
{
  mps_message_handle_t handle = {index, 1U};
  return handle;
}

static int test_push_and_pop_order(void)
{
  mps_queue_t queue;
  mps_message_handle_t out;

  mps_queue_init(&queue);
  if (!mps_queue_push(&queue, make_handle(2U))) return 1;
  if (!mps_queue_push(&queue, make_handle(5U))) return 1;
  if (!mps_queue_pop(&queue, &out) || out.index != 2U) return 1;
  if (!mps_queue_pop(&queue, &out) || out.index != 5U) return 1;
  if (mps_queue_pop(&queue, &out)) return 1;

  return 0;
}

static int test_full_and_wraparound(void)
{
  mps_queue_t queue;
  mps_message_handle_t out;

  mps_queue_init(&queue);
  for (uint16_t i = 0U; i < MPS_QUEUE_CAPACITY; i++)
  {
    if (!mps_queue_push(&queue, make_handle(i))) return 1;
  }
  if (mps_queue_push(&queue, make_handle(9U))) return 1;

  for (uint16_t i = 0U; i < MPS_QUEUE_CAPACITY; i++)
  {
    if (!mps_queue_pop(&queue, &out) || out.index != i) return 1;
  }

  if (!mps_queue_push(&queue, make_handle(7U))) return 1;
  if (!mps_queue_pop(&queue, &out) || out.index != 7U) return 1;

  return 0;
}

static int test_invalid_arguments(void)
{
  mps_queue_t queue;
  mps_message_handle_t handle = make_handle(1U);

  mps_queue_init(&queue);
  if (mps_queue_push(NULL, handle)) return 1;
  if (mps_queue_pop(NULL, &handle)) return 1;
  if (mps_queue_pop(&queue, NULL)) return 1;

  return 0;
}

int main(void)
{
  int failures = 0;

  failures += test_push_and_pop_order();
  failures += test_full_and_wraparound();
  failures += test_invalid_arguments();

  if (failures != 0)
  {
    fprintf(stderr, "%d queue test(s) failed.\n", failures);
    return 1;
  }

  puts("All queue tests passed.");
  return 0;
}
