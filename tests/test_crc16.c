#include "mps_crc16.h"

#include <inttypes.h>
#include <stdio.h>

static int expect_crc(const char *test_name,
                      uint16_t expected,
                      uint16_t actual)
{
  if (actual == expected) {
    return 0;
  }

  fprintf(stderr,
          "%s: expected 0x%04" PRIX16 ", got 0x%04" PRIX16 "\n",
          test_name,
          expected,
          actual);
  return 1;
}

static int test_empty_input(void)
{
  return expect_crc("empty input",
                    UINT16_C(0xFFFF),
                    mps_crc16_ccitt_false(NULL, 0U));
}

static int test_standard_check_value(void)
{
  static const uint8_t input[] = "123456789";

  return expect_crc("standard check value",
                    UINT16_C(0x29B1),
                    mps_crc16_ccitt_false(input, sizeof(input) - 1U));
}

static int test_control_led_frame(void)
{
  static const uint8_t frame_without_crc[] = {
      0x4D, 0x50,
      0x01, 0x01, 0x00,
      0x01, 0x00,
      0x01, 0x00,
      0x01
  };

  return expect_crc("control/led frame",
                    UINT16_C(0x65CD),
                    mps_crc16_ccitt_false(frame_without_crc,
                                          sizeof(frame_without_crc)));
}

static int test_incremental_update_matches_one_shot(void)
{
  static const uint8_t input[] = "123456789";
  uint16_t incremental_crc = MPS_CRC16_CCITT_FALSE_INITIAL_VALUE;
  const uint16_t one_shot_crc =
      mps_crc16_ccitt_false(input, sizeof(input) - 1U);

  incremental_crc = mps_crc16_ccitt_false_update(incremental_crc,
                                                  input,
                                                  4U);
  incremental_crc = mps_crc16_ccitt_false_update(incremental_crc,
                                                  &input[4],
                                                  (sizeof(input) - 1U) - 4U);

  return expect_crc("incremental update", one_shot_crc, incremental_crc);
}

int main(void)
{
  int failures = 0;

  failures += test_empty_input();
  failures += test_standard_check_value();
  failures += test_control_led_frame();
  failures += test_incremental_update_matches_one_shot();

  if (failures != 0) {
    fprintf(stderr, "%d CRC-16 test(s) failed.\n", failures);
    return 1;
  }

  puts("All CRC-16 tests passed.");
  return 0;
}
