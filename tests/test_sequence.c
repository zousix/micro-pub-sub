#include "mps_sequence.h"

#include <stdbool.h>
#include <stdint.h>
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

static int expect_u32(const char *test_name,
                      uint32_t expected,
                      uint32_t actual)
{
  if (actual == expected)
  {
    return 0;
  }

  fprintf(stderr,
          "%s: expected %lu, got %lu\n",
          test_name,
          (unsigned long)expected,
          (unsigned long)actual);
  return 1;
}

static int expect_seq_result(const char *test_name,
                             mps_seq_result_t expected,
                             mps_seq_result_t actual)
{
  if (actual == expected)
  {
    return 0;
  }

  fprintf(stderr,
          "%s: expected sequence result %d, got %d\n",
          test_name,
          (int)expected,
          (int)actual);
  return 1;
}

static int test_first_reliable_sequence(void)
{
  return expect_u32("first reliable sequence", 1U, mps_seq_next(0U));
}

static int test_sequence_increments(void)
{
  int failures = 0;

  failures += expect_u32("sequence after one", 2U, mps_seq_next(1U));
  failures += expect_u32("ordinary sequence increment",
                         12346U,
                         mps_seq_next(12345U));

  return failures;
}

static int test_sequence_wraps_and_skips_zero(void)
{
  int failures = 0;

  failures += expect_u32("sequence before maximum",
                         UINT32_MAX,
                         mps_seq_next(UINT32_MAX - 1U));
  failures += expect_u32("sequence wrap",
                         1U,
                         mps_seq_next(UINT32_MAX));

  return failures;
}

static int test_ack_matches_pending_sequence(void)
{
  int failures = 0;

  failures += expect_true("matching ACK",
                          mps_seq_ack_matches(5U, 5U));
  failures += expect_false("older ACK",
                           mps_seq_ack_matches(5U, 4U));
  failures += expect_false("zero ACK",
                           mps_seq_ack_matches(5U, 0U));
  failures += expect_false("no pending sequence",
                           mps_seq_ack_matches(0U, 0U));
  failures += expect_false("ACK while nothing is pending",
                           mps_seq_ack_matches(0U, 5U));
  failures += expect_true("matching maximum ACK",
                          mps_seq_ack_matches(UINT32_MAX, UINT32_MAX));

  return failures;
}

static int test_receive_sequence_classification(void)
{
  int failures = 0;

  failures += expect_seq_result("first received sequence",
                                MPS_SEQ_NEW,
                                mps_seq_classify(0U, 1U));
  failures += expect_seq_result("next received sequence",
                                MPS_SEQ_NEW,
                                mps_seq_classify(5U, 6U));
  failures += expect_seq_result("repeated received sequence",
                                MPS_SEQ_REPEAT,
                                mps_seq_classify(5U, 5U));
  failures += expect_seq_result("skipped received sequence",
                                MPS_SEQ_BAD,
                                mps_seq_classify(5U, 7U));
  failures += expect_seq_result("zero received sequence",
                                MPS_SEQ_BAD,
                                mps_seq_classify(5U, 0U));
  failures += expect_seq_result("wrapped received sequence",
                                MPS_SEQ_NEW,
                                mps_seq_classify(UINT32_MAX, 1U));
  failures += expect_seq_result("maximum received sequence",
                                MPS_SEQ_NEW,
                                mps_seq_classify(UINT32_MAX - 1U,
                                                 UINT32_MAX));
  failures += expect_seq_result("repeated maximum sequence",
                                MPS_SEQ_REPEAT,
                                mps_seq_classify(UINT32_MAX,
                                                 UINT32_MAX));
  failures += expect_seq_result("zero initial sequence",
                                MPS_SEQ_BAD,
                                mps_seq_classify(0U, 0U));

  return failures;
}

int main(void)
{
  int failures = 0;

  failures += test_first_reliable_sequence();
  failures += test_sequence_increments();
  failures += test_sequence_wraps_and_skips_zero();
  failures += test_ack_matches_pending_sequence();
  failures += test_receive_sequence_classification();

  if (failures != 0)
  {
    fprintf(stderr, "%d sequence test(s) failed.\n", failures);
    return 1;
  }

  puts("All sequence tests passed.");
  return 0;
}
