#include "mps_retain.h"

#include <stdio.h>

static int test_set_and_get(void)
{
  mps_message_pool_t pool;
  mps_retain_t retain;
  mps_message_handle_t original;
  mps_message_handle_t received;

  mps_message_pool_init(&pool);
  mps_retain_init(&retain);

  if (!mps_message_pool_allocate(&pool, &original)) return 1;
  if (!mps_retain_set(&retain, &pool, 0x0003U, original)) return 1;
  if (!mps_message_pool_release(&pool, original)) return 1;

  if (!mps_retain_get(&retain, &pool, 0x0003U, &received)) return 1;
  if (received.index != original.index
      || received.generation != original.generation) return 1;
  if (mps_message_pool_get_frame(&pool, received) == NULL) return 1;
  if (!mps_message_pool_release(&pool, received)) return 1;

  return 0;
}

static int test_replace(void)
{
  mps_message_pool_t pool;
  mps_retain_t retain;
  mps_message_handle_t old_handle;
  mps_message_handle_t new_handle;
  mps_message_handle_t received;

  mps_message_pool_init(&pool);
  mps_retain_init(&retain);

  if (!mps_message_pool_allocate(&pool, &old_handle)) return 1;
  if (!mps_retain_set(&retain, &pool, 0x0003U, old_handle)) return 1;
  if (!mps_message_pool_release(&pool, old_handle)) return 1;

  if (!mps_message_pool_allocate(&pool, &new_handle)) return 1;
  if (!mps_retain_set(&retain, &pool, 0x0003U, new_handle)) return 1;
  if (mps_message_pool_get_frame(&pool, old_handle) != NULL) return 1;
  if (!mps_message_pool_release(&pool, new_handle)) return 1;

  if (!mps_retain_get(&retain, &pool, 0x0003U, &received)) return 1;
  if (received.index != new_handle.index
      || received.generation != new_handle.generation) return 1;
  if (!mps_message_pool_release(&pool, received)) return 1;

  return 0;
}

static int test_full_table(void)
{
  mps_message_pool_t pool;
  mps_retain_t retain;
  mps_message_handle_t handles[MPS_RETAIN_CAPACITY + 1U];

  mps_message_pool_init(&pool);
  mps_retain_init(&retain);

  for (uint16_t i = 0U; i < MPS_RETAIN_CAPACITY; i++)
  {
    if (!mps_message_pool_allocate(&pool, &handles[i])) return 1;
    if (!mps_retain_set(&retain, &pool, (uint16_t)(i + 1U), handles[i]))
      return 1;
    if (!mps_message_pool_release(&pool, handles[i])) return 1;
  }

  if (!mps_message_pool_allocate(&pool, &handles[MPS_RETAIN_CAPACITY]))
    return 1;
  if (mps_retain_set(&retain, &pool, 0x0100U,
                     handles[MPS_RETAIN_CAPACITY])) return 1;
  if (!mps_message_pool_release(&pool, handles[MPS_RETAIN_CAPACITY]))
    return 1;

  return 0;
}

static int test_invalid_arguments(void)
{
  mps_message_pool_t pool;
  mps_retain_t retain;
  mps_message_handle_t handle;

  mps_message_pool_init(&pool);
  mps_retain_init(&retain);
  if (!mps_message_pool_allocate(&pool, &handle)) return 1;

  if (mps_retain_set(NULL, &pool, 1U, handle)) return 1;
  if (mps_retain_set(&retain, NULL, 1U, handle)) return 1;
  if (mps_retain_set(&retain, &pool, 0U, handle)) return 1;
  if (mps_retain_get(NULL, &pool, 1U, &handle)) return 1;
  if (mps_retain_get(&retain, NULL, 1U, &handle)) return 1;
  if (mps_retain_get(&retain, &pool, 1U, NULL)) return 1;
  if (mps_retain_get(&retain, &pool, 1U, &handle)) return 1;
  if (!mps_message_pool_release(&pool, handle)) return 1;

  return 0;
}

static int test_invalid_handle_recovery(void)
{
  mps_message_pool_t pool;
  mps_retain_t retain;
  mps_message_handle_t old_handle;
  mps_message_handle_t new_handle;
  mps_message_handle_t out_handle;

  mps_message_pool_init(&pool);
  mps_retain_init(&retain);

  if (!mps_message_pool_allocate(&pool, &old_handle)) return 1;
  if (!mps_message_pool_release(&pool, old_handle)) return 1;
  if (mps_retain_set(&retain, &pool, 1U, old_handle)) return 1;

  if (!mps_message_pool_allocate(&pool, &old_handle)) return 1;
  if (!mps_retain_set(&retain, &pool, 1U, old_handle)) return 1;
  if (!mps_message_pool_release(&pool, old_handle)) return 1;

  retain.entries[0].handle.generation++;
  if (mps_retain_get(&retain, &pool, 1U, &out_handle)) return 1;

  if (!mps_message_pool_allocate(&pool, &new_handle)) return 1;
  if (mps_retain_set(&retain, &pool, 1U, new_handle)) return 1;
  if (!mps_message_pool_release(&pool, new_handle)) return 1;
  if (mps_message_pool_get_frame(&pool, new_handle) != NULL) return 1;

  return 0;
}

int main(void)
{
  int failures = 0;

  failures += test_set_and_get();
  failures += test_replace();
  failures += test_full_table();
  failures += test_invalid_arguments();
  failures += test_invalid_handle_recovery();

  if (failures != 0)
  {
    fprintf(stderr, "%d retain test(s) failed.\n", failures);
    return 1;
  }

  puts("All retain tests passed.");
  return 0;
}
