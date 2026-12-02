#include "mps_crc16.h"
#include "mps_link_header.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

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

static int expect_decode_result(const char *test_name,
                                mps_link_decode_result_t expected,
                                mps_link_decode_result_t actual)
{
  if (actual == expected)
  {
    return 0;
  }

  fprintf(stderr,
          "%s: expected decode result %d, got %d\n",
          test_name,
          (int)expected,
          (int)actual);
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

static int expect_bytes(const char *test_name,
                        const uint8_t *expected,
                        const uint8_t *actual,
                        size_t length)
{
  if (memcmp(expected, actual, length) == 0)
  {
    return 0;
  }

  fprintf(stderr, "%s: encoded bytes differ\n", test_name);
  return 1;
}

static int expect_stored_crc(const char *test_name,
                             const uint8_t bytes[MPS_LINK_HEADER_SIZE])
{
  const uint16_t expected_crc = mps_crc16_ccitt_false(bytes, 22U);
  const uint16_t stored_crc =
      (uint16_t)bytes[22]
      | ((uint16_t)bytes[23] << 8U);

  if (stored_crc == expected_crc)
  {
    return 0;
  }

  fprintf(stderr,
          "%s: expected CRC 0x%04X, got 0x%04X\n",
          test_name,
          (unsigned int)expected_crc,
          (unsigned int)stored_crc);
  return 1;
}

static int test_encode_reliable_data_header(void)
{
  static const uint8_t expected_without_crc[] = {
      0x4DU, 0x4CU,
      0x01U,
      0x01U,
      0x0CU, 0x00U,
      0x0CU, 0x00U,
      0x01U, 0x00U, 0x00U, 0x00U,
      0x07U, 0x00U, 0x00U, 0x00U,
      0x78U, 0x56U, 0x34U, 0x12U,
      0x00U, 0x00U
  };
  const mps_link_header_t header = {
      MPS_LINK_FLAG_HAS_DATA,
      12U,
      12U,
      1U,
      7U,
      UINT32_C(0x12345678)
  };
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};
  int failures = 0;

  failures += expect_true(
      "encode reliable data header",
      mps_link_header_encode(&header, bytes));
  failures += expect_bytes("reliable header fields",
                           expected_without_crc,
                           bytes,
                           sizeof(expected_without_crc));
  failures += expect_stored_crc("reliable header CRC", bytes);

  return failures;
}

static int test_encode_ack_only_header(void)
{
  static const uint8_t expected_without_crc[] = {
      0x4DU, 0x4CU,
      0x01U,
      0x00U,
      0x00U, 0x00U,
      0x00U, 0x00U,
      0x00U, 0x00U, 0x00U, 0x00U,
      0x09U, 0x00U, 0x00U, 0x00U,
      0x78U, 0x56U, 0x34U, 0x12U,
      0x00U, 0x00U
  };
  const mps_link_header_t header = {
      0U,
      0U,
      0U,
      0U,
      9U,
      UINT32_C(0x12345678)
  };
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};
  int failures = 0;

  failures += expect_true("encode ACK-only header",
                          mps_link_header_encode(&header, bytes));
  failures += expect_bytes("ACK-only header fields",
                           expected_without_crc,
                           bytes,
                           sizeof(expected_without_crc));
  failures += expect_stored_crc("ACK-only header CRC", bytes);

  return failures;
}

static int test_reject_null_arguments(void)
{
  const mps_link_header_t header = {0U, 0U, 0U, 0U, 0U, 1U};
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};
  int failures = 0;

  failures += expect_false("reject null header",
                           mps_link_header_encode(NULL, bytes));
  failures += expect_false("reject null output",
                           mps_link_header_encode(&header, NULL));

  return failures;
}

static int test_reject_data_without_has_data(void)
{
  const mps_link_header_t header = {0U, 12U, 12U, 0U, 0U, 1U};
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};

  return expect_false("reject length without HAS_DATA",
                      mps_link_header_encode(&header, bytes));
}

static int test_reject_invalid_data_length(void)
{
  const mps_link_header_t too_short = {
      MPS_LINK_FLAG_HAS_DATA, 10U, 10U, 0U, 0U, 1U
  };
  const mps_link_header_t too_long = {
      MPS_LINK_FLAG_HAS_DATA, 268U, 268U, 0U, 0U, 1U
  };
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};
  int failures = 0;

  failures += expect_false("reject short business frame",
                           mps_link_header_encode(&too_short, bytes));
  failures += expect_false("reject oversized business frame",
                           mps_link_header_encode(&too_long, bytes));

  return failures;
}

static int test_reject_wire_length_mismatch(void)
{
  const mps_link_header_t header = {
      MPS_LINK_FLAG_HAS_DATA, 12U, 13U, 0U, 0U, 1U
  };
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};

  return expect_false("reject wire length mismatch",
                      mps_link_header_encode(&header, bytes));
}

static int test_reject_invalid_retransmit(void)
{
  const mps_link_header_t without_data = {
      MPS_LINK_FLAG_RETRANSMIT, 0U, 0U, 1U, 0U, 1U
  };
  const mps_link_header_t zero_sequence = {
      MPS_LINK_FLAG_HAS_DATA | MPS_LINK_FLAG_RETRANSMIT,
      12U,
      12U,
      0U,
      0U,
      1U
  };
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};
  int failures = 0;

  failures += expect_false("reject retransmit without data",
                           mps_link_header_encode(&without_data, bytes));
  failures += expect_false("reject retransmit with sequence zero",
                           mps_link_header_encode(&zero_sequence, bytes));

  return failures;
}

static int test_reject_session_reset_with_data(void)
{
  const mps_link_header_t header = {
      MPS_LINK_FLAG_HAS_DATA | MPS_LINK_FLAG_SESSION_RESET,
      12U,
      12U,
      1U,
      0U,
      1U
  };
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};

  return expect_false("reject session reset with data",
                      mps_link_header_encode(&header, bytes));
}

static bool prepare_reliable_header(uint8_t bytes[MPS_LINK_HEADER_SIZE])
{
  const mps_link_header_t header = {
      MPS_LINK_FLAG_HAS_DATA,
      12U,
      12U,
      1U,
      7U,
      UINT32_C(0x12345678)
  };

  return mps_link_header_encode(&header, bytes);
}

static void refresh_header_crc(uint8_t bytes[MPS_LINK_HEADER_SIZE])
{
  const uint16_t crc = mps_crc16_ccitt_false(bytes, 22U);

  bytes[22] = (uint8_t)(crc & 0xFFU);
  bytes[23] = (uint8_t)(crc >> 8U);
}

static int test_decode_reliable_data_header(void)
{
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};
  mps_link_header_t header = {0U, 0U, 0U, 0U, 0U, 0U};
  int failures = 0;

  if (!prepare_reliable_header(bytes))
  {
    return expect_true("prepare reliable header for decode", false);
  }

  failures += expect_decode_result(
      "decode reliable data header",
      MPS_LINK_DECODE_OK,
      mps_link_header_decode(bytes, &header));
  failures += expect_u32("decoded flags",
                         MPS_LINK_FLAG_HAS_DATA,
                         header.flags);
  failures += expect_u32("decoded valid length", 12U, header.valid_length);
  failures += expect_u32("decoded wire length", 12U, header.wire_length);
  failures += expect_u32("decoded tx sequence", 1U, header.tx_seq);
  failures += expect_u32("decoded ACK sequence", 7U, header.ack_seq);
  failures += expect_u32("decoded session",
                         UINT32_C(0x12345678),
                         header.session_id);

  return failures;
}

static int test_decode_rejects_null_arguments(void)
{
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};
  mps_link_header_t header = {0U, 0U, 0U, 0U, 0U, 0U};
  int failures = 0;

  failures += expect_decode_result(
      "reject null link bytes",
      MPS_LINK_DECODE_INVALID_ARGUMENT,
      mps_link_header_decode(NULL, &header));
  failures += expect_decode_result(
      "reject null decoded header",
      MPS_LINK_DECODE_INVALID_ARGUMENT,
      mps_link_header_decode(bytes, NULL));

  return failures;
}

static int test_decode_rejects_bad_magic(void)
{
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};
  mps_link_header_t header = {0U, 0U, 0U, 0U, 0U, 0U};

  if (!prepare_reliable_header(bytes))
  {
    return expect_true("prepare bad-magic link header", false);
  }
  bytes[0] = 0U;

  return expect_decode_result(
      "reject bad link magic",
      MPS_LINK_DECODE_MAGIC_INVALID,
      mps_link_header_decode(bytes, &header));
}

static int test_decode_rejects_bad_crc(void)
{
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};
  mps_link_header_t header = {0U, 0U, 0U, 0U, 0U, 0U};

  if (!prepare_reliable_header(bytes))
  {
    return expect_true("prepare bad-CRC link header", false);
  }
  bytes[8] ^= 0x01U;

  return expect_decode_result(
      "reject bad link CRC",
      MPS_LINK_DECODE_CRC_MISMATCH,
      mps_link_header_decode(bytes, &header));
}

static int test_decode_rejects_unsupported_version(void)
{
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};
  mps_link_header_t header = {0U, 0U, 0U, 0U, 0U, 0U};

  if (!prepare_reliable_header(bytes))
  {
    return expect_true("prepare unsupported link version", false);
  }
  bytes[2] = 2U;
  refresh_header_crc(bytes);

  return expect_decode_result(
      "reject unsupported link version",
      MPS_LINK_DECODE_VERSION_UNSUPPORTED,
      mps_link_header_decode(bytes, &header));
}

static int test_decode_rejects_nonzero_reserved(void)
{
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};
  mps_link_header_t header = {0U, 0U, 0U, 0U, 0U, 0U};

  if (!prepare_reliable_header(bytes))
  {
    return expect_true("prepare nonzero reserved link header", false);
  }
  bytes[20] = 1U;
  refresh_header_crc(bytes);

  return expect_decode_result(
      "reject nonzero link reserved",
      MPS_LINK_DECODE_RESERVED_INVALID,
      mps_link_header_decode(bytes, &header));
}

static int test_decode_rejects_reserved_flag(void)
{
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};
  mps_link_header_t header = {0U, 0U, 0U, 0U, 0U, 0U};

  if (!prepare_reliable_header(bytes))
  {
    return expect_true("prepare reserved flag link header", false);
  }
  bytes[3] |= 0x10U;
  refresh_header_crc(bytes);

  return expect_decode_result(
      "reject reserved link flag",
      MPS_LINK_DECODE_FLAGS_INVALID,
      mps_link_header_decode(bytes, &header));
}

static int test_decode_rejects_invalid_field_combination(void)
{
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};
  mps_link_header_t header = {0U, 0U, 0U, 0U, 0U, 0U};

  if (!prepare_reliable_header(bytes))
  {
    return expect_true("prepare invalid link fields", false);
  }
  bytes[3] = 0U;
  refresh_header_crc(bytes);

  return expect_decode_result(
      "reject invalid link field combination",
      MPS_LINK_DECODE_FIELDS_INVALID,
      mps_link_header_decode(bytes, &header));
}

static int test_decode_failure_preserves_output(void)
{
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};
  mps_link_header_t header = {
      0xAAU,
      0xBBBBU,
      0xCCCCU,
      UINT32_C(0x11111111),
      UINT32_C(0x22222222),
      UINT32_C(0x33333333)
  };
  const mps_link_header_t expected = header;
  int failures = 0;

  if (!prepare_reliable_header(bytes))
  {
    return expect_true("prepare preserved-output link header", false);
  }
  bytes[0] = 0U;

  failures += expect_decode_result(
      "bad magic for preserved link output",
      MPS_LINK_DECODE_MAGIC_INVALID,
      mps_link_header_decode(bytes, &header));
  failures += expect_bytes("preserve decoded link output",
                           (const uint8_t *)&expected,
                           (const uint8_t *)&header,
                           sizeof(header));

  return failures;
}

static int test_decode_ack_only_header(void)
{
  const mps_link_header_t source = {
      0U,
      0U,
      0U,
      0U,
      9U,
      UINT32_C(0x12345678)
  };
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};
  mps_link_header_t decoded = {0U, 0U, 0U, 0U, 0U, 0U};
  int failures = 0;

  if (!mps_link_header_encode(&source, bytes))
  {
    return expect_true("prepare ACK-only header for decode", false);
  }

  failures += expect_decode_result(
      "decode ACK-only header",
      MPS_LINK_DECODE_OK,
      mps_link_header_decode(bytes, &decoded));
  failures += expect_u32("decoded ACK-only flags", 0U, decoded.flags);
  failures += expect_u32("decoded ACK-only valid length",
                         0U,
                         decoded.valid_length);
  failures += expect_u32("decoded ACK-only wire length",
                         0U,
                         decoded.wire_length);
  failures += expect_u32("decoded ACK-only tx sequence",
                         0U,
                         decoded.tx_seq);
  failures += expect_u32("decoded ACK-only ACK sequence",
                         9U,
                         decoded.ack_seq);
  failures += expect_u32("decoded ACK-only session",
                         UINT32_C(0x12345678),
                         decoded.session_id);

  return failures;
}

static int test_session_reset_round_trip(void)
{
  const mps_link_header_t source = {
      MPS_LINK_FLAG_SESSION_RESET,
      0U,
      0U,
      0U,
      0U,
      200U
  };
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};
  mps_link_header_t decoded = {0U, 0U, 0U, 0U, 0U, 0U};
  int failures = 0;

  failures += expect_true("encode session reset",
                          mps_link_header_encode(&source, bytes));
  failures += expect_decode_result(
      "decode session reset",
      MPS_LINK_DECODE_OK,
      mps_link_header_decode(bytes, &decoded));
  failures += expect_u32("decoded session reset flags",
                         MPS_LINK_FLAG_SESSION_RESET,
                         decoded.flags);
  failures += expect_u32("decoded reset session", 200U, decoded.session_id);

  return failures;
}

static int test_link_error_round_trip(void)
{
  const mps_link_header_t source = {
      MPS_LINK_FLAG_LINK_ERROR,
      0U,
      0U,
      0U,
      9U,
      200U
  };
  uint8_t bytes[MPS_LINK_HEADER_SIZE] = {0U};
  mps_link_header_t decoded = {0U, 0U, 0U, 0U, 0U, 0U};
  int failures = 0;

  failures += expect_true("encode link error",
                          mps_link_header_encode(&source, bytes));
  failures += expect_decode_result(
      "decode link error",
      MPS_LINK_DECODE_OK,
      mps_link_header_decode(bytes, &decoded));
  failures += expect_u32("decoded link error flags",
                         MPS_LINK_FLAG_LINK_ERROR,
                         decoded.flags);
  failures += expect_u32("decoded link error ACK", 9U, decoded.ack_seq);
  failures += expect_u32("decoded link error session", 200U, decoded.session_id);

  return failures;
}

static int test_encode_failure_preserves_output(void)
{
  const mps_link_header_t invalid = {
      0U,
      12U,
      12U,
      0U,
      0U,
      1U
  };
  uint8_t bytes[MPS_LINK_HEADER_SIZE];
  uint8_t expected[MPS_LINK_HEADER_SIZE];
  int failures = 0;

  memset(bytes, 0xA5, sizeof(bytes));
  memcpy(expected, bytes, sizeof(expected));

  failures += expect_false("reject invalid header without output write",
                           mps_link_header_encode(&invalid, bytes));
  failures += expect_bytes("preserve failed encode output",
                           expected,
                           bytes,
                           sizeof(bytes));

  return failures;
}

int main(void)
{
  int failures = 0;

  failures += test_encode_reliable_data_header();
  failures += test_encode_ack_only_header();
  failures += test_reject_null_arguments();
  failures += test_reject_data_without_has_data();
  failures += test_reject_invalid_data_length();
  failures += test_reject_wire_length_mismatch();
  failures += test_reject_invalid_retransmit();
  failures += test_reject_session_reset_with_data();
  failures += test_decode_reliable_data_header();
  failures += test_decode_rejects_null_arguments();
  failures += test_decode_rejects_bad_magic();
  failures += test_decode_rejects_bad_crc();
  failures += test_decode_rejects_unsupported_version();
  failures += test_decode_rejects_nonzero_reserved();
  failures += test_decode_rejects_reserved_flag();
  failures += test_decode_rejects_invalid_field_combination();
  failures += test_decode_failure_preserves_output();
  failures += test_decode_ack_only_header();
  failures += test_session_reset_round_trip();
  failures += test_link_error_round_trip();
  failures += test_encode_failure_preserves_output();

  if (failures != 0)
  {
    fprintf(stderr, "%d link-header test(s) failed.\n", failures);
    return 1;
  }

  puts("All link-header tests passed.");
  return 0;
}
