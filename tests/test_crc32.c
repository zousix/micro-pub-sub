#include "mps_crc32.h"

#include <inttypes.h>
#include <stdio.h>

static int expect_crc(const char *test_name, uint32_t expected, uint32_t actual)
{
  if (actual == expected)
  {
    return 0;
  }

  fprintf(stderr,
          "%s: expected 0x%08" PRIX32 ", got 0x%08" PRIX32 "\n",
          test_name,
          expected,
          actual);
  return 1;
}

static int test_empty_input(void)
{
  return expect_crc("empty input", UINT32_C(0x00000000), mps_crc32(NULL, 0));
}

static int test_standard_check_value(void)
{
  static const uint8_t input[] = "123456789";

  return expect_crc("standard check value",
                    UINT32_C(0xCBF43926),
                    mps_crc32(input, sizeof(input) - 1));
}

int main(void)
{
  int failures = 0;

  failures += test_empty_input();
  failures += test_standard_check_value();

  if (failures != 0)
  {
    fprintf(stderr, "%d CRC-32 test(s) failed.\n", failures);
    return 1;
  }

  puts("All CRC-32 tests passed.");
  return 0;
}
