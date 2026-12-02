#include "mps_message_pool.h"

#include <stdbool.h>
#include <stdio.h>

static int expect_true(const char *test_name, bool condition)
{
  if (condition)
  {
    return 0;
  }

  fprintf(stderr, "%s: expected true\n", test_name);
  return 1;
}

static int expect_false(const char *test_name, bool condition)
{
  if (!condition)
  {
    return 0;
  }

  fprintf(stderr, "%s: expected false\n", test_name);
  return 1;
}

static int test_allocate_and_release(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  int failures = 0;
  bool allocated;

  mps_message_pool_init(&pool);

  allocated = mps_message_pool_allocate(&pool, &handle);
  failures += expect_true("allocate from empty pool", allocated);
  if (!allocated)
  {
    return failures;
  }

  failures += expect_true("allocated handle index is in range",
                          handle.index < MPS_MESSAGE_POOL_CAPACITY);
  failures += expect_true("release allocated handle",
                          mps_message_pool_release(&pool, handle));
  failures += expect_false("reject duplicate release",
                           mps_message_pool_release(&pool, handle));

  return failures;
}

static int test_reallocate_rejects_stale_handle(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t first_handle;
  mps_message_handle_t second_handle;
  int failures = 0;

  mps_message_pool_init(&pool);

  if (!mps_message_pool_allocate(&pool, &first_handle))
  {
    return expect_true("first allocation for reuse", false);
  }

  failures += expect_true("release before reuse",
                          mps_message_pool_release(&pool, first_handle));

  if (!mps_message_pool_allocate(&pool, &second_handle))
  {
    return failures + expect_true("second allocation for reuse", false);
  }

  failures += expect_true("reuses released block",
                          second_handle.index == first_handle.index);
  failures += expect_true("changes generation on reuse",
                          second_handle.generation != first_handle.generation);
  failures += expect_false("reject stale handle",
                           mps_message_pool_release(&pool, first_handle));
  failures += expect_true("release current handle",
                          mps_message_pool_release(&pool, second_handle));

  return failures;
}

static int test_pool_exhaustion(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t handles[MPS_MESSAGE_POOL_CAPACITY];
  mps_message_handle_t extra_handle;
  int failures = 0;

  mps_message_pool_init(&pool);

  for (uint16_t i = 0U; i < MPS_MESSAGE_POOL_CAPACITY; i++)
  {
    failures += expect_true("allocate every pool block",
                            mps_message_pool_allocate(&pool, &handles[i]));
  }

  failures += expect_false("reject allocation when pool is exhausted",
                           mps_message_pool_allocate(&pool, &extra_handle));

  for (uint16_t i = 0U; i < MPS_MESSAGE_POOL_CAPACITY; i++)
  {
    failures += expect_true("release every pool block",
                            mps_message_pool_release(&pool, handles[i]));
  }

  return failures;
}

static int test_retain_requires_matching_releases(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  int failures = 0;

  mps_message_pool_init(&pool);

  if (!mps_message_pool_allocate(&pool, &handle))
  {
    return expect_true("allocation before retain", false);
  }

  failures += expect_true("retain allocated handle",
                          mps_message_pool_retain(&pool, handle));
  failures += expect_true("release first reference",
                          mps_message_pool_release(&pool, handle));
  failures += expect_true("release retained reference",
                          mps_message_pool_release(&pool, handle));
  failures += expect_false("reject release after final reference",
                           mps_message_pool_release(&pool, handle));

  return failures;
}

static int test_get_frame_validates_handle(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t old_handle;
  mps_message_handle_t current_handle;
  mps_message_handle_t out_of_range_handle = {
      MPS_MESSAGE_POOL_CAPACITY,
      1U
  };
  int failures = 0;

  mps_message_pool_init(&pool);

  if (!mps_message_pool_allocate(&pool, &old_handle))
  {
    return expect_true("allocation before frame access", false);
  }

  failures += expect_true("get frame for valid handle",
                          mps_message_pool_get_frame(&pool, old_handle) != NULL);
  failures += expect_true("release before stale frame access",
                          mps_message_pool_release(&pool, old_handle));
  failures += expect_true("reject released frame handle",
                          mps_message_pool_get_frame(&pool, old_handle) == NULL);

  if (!mps_message_pool_allocate(&pool, &current_handle))
  {
    return failures + expect_true("allocation after frame release", false);
  }

  failures += expect_true("reject stale frame handle",
                          mps_message_pool_get_frame(&pool, old_handle) == NULL);
  failures += expect_true("get frame for current generation",
                          mps_message_pool_get_frame(&pool, current_handle) != NULL);
  failures += expect_true("reject out-of-range frame handle",
                          mps_message_pool_get_frame(&pool,
                                                     out_of_range_handle) == NULL);
  failures += expect_true("release current frame handle",
                          mps_message_pool_release(&pool, current_handle));

  return failures;
}

static int test_frame_length_bounds_and_lifetime(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  uint16_t frame_length = 0U;
  int failures = 0;

  mps_message_pool_init(&pool);

  if (!mps_message_pool_allocate(&pool, &handle))
  {
    return expect_true("allocation before frame length", false);
  }

  failures += expect_true(
      "set maximum frame length",
      mps_message_pool_set_frame_length(&pool,
                                        handle,
                                        MPS_MESSAGE_MAX_FRAME_SIZE));
  failures += expect_true(
      "get maximum frame length",
      mps_message_pool_get_frame_length(&pool, handle, &frame_length));
  failures += expect_true("maximum frame length value",
                          frame_length == MPS_MESSAGE_MAX_FRAME_SIZE);
  failures += expect_false(
      "reject null frame length output",
      mps_message_pool_get_frame_length(&pool, handle, NULL));

  failures += expect_false(
      "reject oversized frame length",
      mps_message_pool_set_frame_length(
          &pool,
          handle,
          MPS_MESSAGE_MAX_FRAME_SIZE + 1U));

  frame_length = 0U;
  failures += expect_true(
      "get frame length after rejected update",
      mps_message_pool_get_frame_length(&pool, handle, &frame_length));
  failures += expect_true("rejected update preserves frame length",
                          frame_length == MPS_MESSAGE_MAX_FRAME_SIZE);

  failures += expect_true("release before invalid length access",
                          mps_message_pool_release(&pool, handle));
  failures += expect_false(
      "reject length update after release",
      mps_message_pool_set_frame_length(&pool, handle, 1U));
  failures += expect_false(
      "reject length read after release",
      mps_message_pool_get_frame_length(&pool, handle, &frame_length));

  return failures;
}

static int test_pool_statistics(void)
{
  mps_message_pool_t pool;
  mps_message_pool_stats_t stats;
  mps_message_handle_t first_handle;
  mps_message_handle_t second_handle;
  int failures = 0;

  mps_message_pool_init(&pool);
  mps_message_pool_get_stats(&pool, &stats);

  failures += expect_true("initial used count", stats.used_count == 0U);
  failures += expect_true("initial peak used count",
                          stats.peak_used_count == 0U);
  failures += expect_true("initial allocation failure count",
                          stats.allocation_failure_count == 0U);
  failures += expect_true("initial retain failure count",
                          stats.retain_failure_count == 0U);
  failures += expect_true("initial release failure count",
                          stats.release_failure_count == 0U);

  if (!mps_message_pool_allocate(&pool, &first_handle))
  {
    return failures + expect_true("first allocation for statistics", false);
  }
  if (!mps_message_pool_allocate(&pool, &second_handle))
  {
    return failures + expect_true("second allocation for statistics", false);
  }

  mps_message_pool_get_stats(&pool, &stats);
  failures += expect_true("used count after two allocations",
                          stats.used_count == 2U);
  failures += expect_true("peak after two allocations",
                          stats.peak_used_count == 2U);

  failures += expect_true("retain does not allocate a block",
                          mps_message_pool_retain(&pool, first_handle));
  failures += expect_true("release second block",
                          mps_message_pool_release(&pool, second_handle));

  mps_message_pool_get_stats(&pool, &stats);
  failures += expect_true("used count after one block is reclaimed",
                          stats.used_count == 1U);
  failures += expect_true("peak remains historical maximum",
                          stats.peak_used_count == 2U);

  failures += expect_true("release first reference",
                          mps_message_pool_release(&pool, first_handle));
  failures += expect_true("release retained reference",
                          mps_message_pool_release(&pool, first_handle));

  mps_message_pool_get_stats(&pool, &stats);
  failures += expect_true("used count after all releases",
                          stats.used_count == 0U);
  failures += expect_true("peak remains after all releases",
                          stats.peak_used_count == 2U);

  return failures;
}

static int test_reference_failure_statistics(void)
{
  mps_message_pool_t pool;
  mps_message_pool_stats_t stats;
  mps_message_handle_t handle;
  mps_message_handle_t stale_handle;
  mps_message_handle_t invalid_handle = {
      MPS_MESSAGE_POOL_CAPACITY,
      1U
  };
  int failures = 0;

  mps_message_pool_init(&pool);

  failures += expect_false("count invalid retain",
                           mps_message_pool_retain(&pool, invalid_handle));

  if (!mps_message_pool_allocate(&pool, &handle))
  {
    return failures + expect_true("allocation for failure statistics", false);
  }

  stale_handle = handle;
  failures += expect_true("release before duplicate statistic",
                          mps_message_pool_release(&pool, handle));
  failures += expect_false("count duplicate release",
                           mps_message_pool_release(&pool, handle));

  if (!mps_message_pool_allocate(&pool, &handle))
  {
    return failures + expect_true("reallocation for stale statistic", false);
  }

  failures += expect_false("count stale release",
                           mps_message_pool_release(&pool, stale_handle));
  failures += expect_true("release after stale statistic",
                          mps_message_pool_release(&pool, handle));

  mps_message_pool_get_stats(&pool, &stats);
  failures += expect_true("retain failure count value",
                          stats.retain_failure_count == 1U);
  failures += expect_true("release failure count value",
                          stats.release_failure_count == 2U);

  return failures;
}

static int test_generation_wrap_skips_zero(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  int failures = 0;

  mps_message_pool_init(&pool);
  pool.blocks[0].generation = UINT16_MAX;

  if (!mps_message_pool_allocate(&pool, &handle))
  {
    return expect_true("allocation at generation wrap", false);
  }

  failures += expect_true("generation wrap skips zero",
                          handle.generation == 1U);
  failures += expect_true("release generation after wrap",
                          mps_message_pool_release(&pool, handle));

  return failures;
}

static int test_allocation_failure_statistic(void)
{
  mps_message_pool_t pool;
  mps_message_pool_stats_t stats;
  mps_message_handle_t handles[MPS_MESSAGE_POOL_CAPACITY];
  mps_message_handle_t extra_handle;
  int failures = 0;

  mps_message_pool_init(&pool);

  for (uint16_t i = 0U; i < MPS_MESSAGE_POOL_CAPACITY; i++)
  {
    failures += expect_true("fill pool for failure statistic",
                            mps_message_pool_allocate(&pool, &handles[i]));
  }

  failures += expect_false("exhaust pool for failure statistic",
                           mps_message_pool_allocate(&pool, &extra_handle));

  mps_message_pool_get_stats(&pool, &stats);
  failures += expect_true("used count at capacity",
                          stats.used_count == MPS_MESSAGE_POOL_CAPACITY);
  failures += expect_true("peak count at capacity",
                          stats.peak_used_count == MPS_MESSAGE_POOL_CAPACITY);
  failures += expect_true("allocation failure is counted",
                          stats.allocation_failure_count == 1U);

  for (uint16_t i = 0U; i < MPS_MESSAGE_POOL_CAPACITY; i++)
  {
    failures += expect_true("release after failure statistic",
                            mps_message_pool_release(&pool, handles[i]));
  }

  return failures;
}

int main(void)
{
  int failures = 0;

  failures += test_allocate_and_release();
  failures += test_reallocate_rejects_stale_handle();
  failures += test_pool_exhaustion();
  failures += test_retain_requires_matching_releases();
  failures += test_get_frame_validates_handle();
  failures += test_frame_length_bounds_and_lifetime();
  failures += test_pool_statistics();
  failures += test_allocation_failure_statistic();
  failures += test_reference_failure_statistics();
  failures += test_generation_wrap_skips_zero();

  if (failures != 0)
  {
    fprintf(stderr, "%d message-pool test(s) failed.\n", failures);
    return 1;
  }

  puts("All message-pool tests passed.");
  return 0;
}
