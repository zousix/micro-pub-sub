#include "mps_crc16.h"
#include "mps_frame.h"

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

static int expect_u16(const char *test_name,
                      uint16_t expected,
                      uint16_t actual)
{
  if (actual == expected)
  {
    return 0;
  }

  fprintf(stderr,
          "%s: expected %u, got %u\n",
          test_name,
          (unsigned int)expected,
          (unsigned int)actual);
  return 1;
}

static int expect_decode_result(const char *test_name,
                                mps_frame_decode_result_t expected,
                                mps_frame_decode_result_t actual)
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

static int expect_bytes(const char *test_name,
                        const uint8_t *expected,
                        const uint8_t *actual,
                        size_t length)
{
  if (memcmp(expected, actual, length) == 0)
  {
    return 0;
  }

  fprintf(stderr, "%s: frame bytes differ\n", test_name);
  return 1;
}

static int expect_stored_crc(const char *test_name,
                             const uint8_t *frame,
                             uint16_t frame_length)
{
  const uint16_t crc_offset = frame_length - 2U;
  const uint16_t expected_crc =
      mps_crc16_ccitt_false(frame, crc_offset);
  const uint16_t stored_crc =
      (uint16_t)frame[crc_offset]
      | ((uint16_t)frame[crc_offset + 1U] << 8U);

  return expect_u16(test_name, expected_crc, stored_crc);
}

static void refresh_frame_crc(uint8_t *frame, uint16_t frame_length)
{
  const uint16_t crc_offset = frame_length - 2U;
  const uint16_t crc = mps_crc16_ccitt_false(frame, crc_offset);

  frame[crc_offset] = (uint8_t)(crc & 0xFFU);
  frame[crc_offset + 1U] = (uint8_t)(crc >> 8U);
}

static bool prepare_control_led_frame(mps_message_pool_t *pool,
                                      mps_message_handle_t *out_handle,
                                      uint8_t **out_frame,
                                      uint16_t *out_frame_length)
{
  static const uint8_t payload[] = {0x01U};

  mps_message_pool_init(pool);
  if (!mps_message_pool_allocate(pool, out_handle))
  {
    return false;
  }
  if (!mps_frame_encode(pool,
                        *out_handle,
                        0x0001U,
                        payload,
                        sizeof(payload)))
  {
    return false;
  }

  *out_frame = mps_message_pool_get_frame(pool, *out_handle);
  if (*out_frame == NULL)
  {
    return false;
  }

  return mps_message_pool_get_frame_length(pool,
                                           *out_handle,
                                           out_frame_length);
}

static int test_encode_control_led_on(void)
{
  static const uint8_t payload[] = {0x01U};
  static const uint8_t expected_frame[] = {
      0x4DU, 0x50U,
      0x01U, 0x01U, 0x00U,
      0x01U, 0x00U,
      0x01U, 0x00U,
      0x01U,
      0xCDU, 0x65U
  };
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  uint8_t *frame;
  uint16_t frame_length = 0U;
  int failures = 0;

  mps_message_pool_init(&pool);
  if (!mps_message_pool_allocate(&pool, &handle))
  {
    return expect_true("allocate control/led frame", false);
  }

  failures += expect_true(
      "encode control/led=1",
      mps_frame_encode(&pool, handle, 0x0001U, payload, sizeof(payload)));
  failures += expect_true(
      "read control/led frame length",
      mps_message_pool_get_frame_length(&pool, handle, &frame_length));
  failures += expect_u16("control/led frame length",
                         sizeof(expected_frame),
                         frame_length);

  frame = mps_message_pool_get_frame(&pool, handle);
  failures += expect_true("read control/led frame", frame != NULL);
  if (frame != NULL && frame_length == sizeof(expected_frame))
  {
    failures += expect_bytes("control/led frame bytes",
                             expected_frame,
                             frame,
                             sizeof(expected_frame));
  }

  return failures;
}

static int test_encode_empty_payload(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  uint8_t *frame;
  uint16_t frame_length = 0U;
  int failures = 0;

  mps_message_pool_init(&pool);
  if (!mps_message_pool_allocate(&pool, &handle))
  {
    return expect_true("allocate empty frame", false);
  }

  failures += expect_true(
      "encode empty payload",
      mps_frame_encode(&pool, handle, 0x0001U, NULL, 0U));
  failures += expect_true(
      "read empty frame length",
      mps_message_pool_get_frame_length(&pool, handle, &frame_length));
  failures += expect_u16("empty frame length", 11U, frame_length);

  frame = mps_message_pool_get_frame(&pool, handle);
  failures += expect_true("read empty frame", frame != NULL);
  if (frame != NULL && frame_length == 11U)
  {
    failures += expect_u16("empty payload length field",
                           0U,
                           (uint16_t)frame[7] | ((uint16_t)frame[8] << 8U));
    failures += expect_stored_crc("empty frame CRC", frame, frame_length);
  }

  return failures;
}

static int test_encode_maximum_payload(void)
{
  uint8_t payload[256];
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  uint8_t *frame;
  uint16_t frame_length = 0U;
  int failures = 0;

  for (uint16_t i = 0U; i < sizeof(payload); i++)
  {
    payload[i] = (uint8_t)i;
  }

  mps_message_pool_init(&pool);
  if (!mps_message_pool_allocate(&pool, &handle))
  {
    return expect_true("allocate maximum frame", false);
  }

  failures += expect_true(
      "encode maximum payload",
      mps_frame_encode(&pool, handle, 0x1234U, payload, sizeof(payload)));
  failures += expect_true(
      "read maximum frame length",
      mps_message_pool_get_frame_length(&pool, handle, &frame_length));
  failures += expect_u16("maximum frame length", 267U, frame_length);

  frame = mps_message_pool_get_frame(&pool, handle);
  failures += expect_true("read maximum frame", frame != NULL);
  if (frame != NULL && frame_length == 267U)
  {
    failures += expect_u16("maximum topic field",
                           0x1234U,
                           (uint16_t)frame[5] | ((uint16_t)frame[6] << 8U));
    failures += expect_u16("maximum payload length field",
                           256U,
                           (uint16_t)frame[7] | ((uint16_t)frame[8] << 8U));
    failures += expect_bytes("maximum payload bytes",
                             payload,
                             &frame[9],
                             sizeof(payload));
    failures += expect_stored_crc("maximum frame CRC", frame, frame_length);
  }

  return failures;
}

static int test_reject_invalid_topic(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t handle;

  mps_message_pool_init(&pool);
  if (!mps_message_pool_allocate(&pool, &handle))
  {
    return expect_true("allocate invalid-topic frame", false);
  }

  return expect_false(
      "reject topic zero",
      mps_frame_encode(&pool, handle, 0U, NULL, 0U));
}

static int test_reject_oversized_payload(void)
{
  uint8_t payload[257] = {0U};
  mps_message_pool_t pool;
  mps_message_handle_t handle;

  mps_message_pool_init(&pool);
  if (!mps_message_pool_allocate(&pool, &handle))
  {
    return expect_true("allocate oversized frame", false);
  }

  return expect_false(
      "reject oversized payload",
      mps_frame_encode(&pool, handle, 0x0001U, payload, sizeof(payload)));
}

static int test_decode_control_led_on(void)
{
  static const uint8_t payload[] = {0x01U};
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  mps_frame_view_t view = {0U, NULL, 0U};
  int failures = 0;

  mps_message_pool_init(&pool);
  if (!mps_message_pool_allocate(&pool, &handle))
  {
    return expect_true("allocate frame for decode", false);
  }
  if (!mps_frame_encode(&pool, handle, 0x0001U, payload, sizeof(payload)))
  {
    return expect_true("prepare frame for decode", false);
  }

  failures += expect_decode_result(
      "decode control/led=1",
      MPS_FRAME_DECODE_OK,
      mps_frame_decode(&pool, handle, &view));
  failures += expect_u16("decoded topic", 0x0001U, view.topic_id);
  failures += expect_u16("decoded payload length", 1U, view.payload_length);
  failures += expect_true("decoded payload address", view.payload != NULL);
  if (view.payload != NULL)
  {
    failures += expect_u16("decoded payload value", 1U, view.payload[0]);
  }

  return failures;
}

static int test_decode_rejects_short_frame(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  mps_frame_view_t view = {0U, NULL, 0U};

  mps_message_pool_init(&pool);
  if (!mps_message_pool_allocate(&pool, &handle))
  {
    return expect_true("allocate short frame", false);
  }
  if (!mps_message_pool_set_frame_length(&pool, handle, 10U))
  {
    return expect_true("set short frame length", false);
  }

  return expect_decode_result(
      "reject frame shorter than 11 bytes",
      MPS_FRAME_DECODE_LENGTH_INVALID,
      mps_frame_decode(&pool, handle, &view));
}

static int test_decode_rejects_oversized_payload_length(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  mps_frame_view_t view = {0U, NULL, 0U};
  uint8_t *frame;

  mps_message_pool_init(&pool);
  if (!mps_message_pool_allocate(&pool, &handle))
  {
    return expect_true("allocate oversized declared payload", false);
  }

  frame = mps_message_pool_get_frame(&pool, handle);
  if (frame == NULL)
  {
    return expect_true("get oversized declared payload frame", false);
  }
  frame[0] = 0x4DU;
  frame[1] = 0x50U;
  frame[7] = 0x01U;
  frame[8] = 0x01U;
  if (!mps_message_pool_set_frame_length(&pool, handle, 11U))
  {
    return expect_true("set oversized declared payload length", false);
  }

  return expect_decode_result(
      "reject declared payload over 256 bytes",
      MPS_FRAME_DECODE_LENGTH_INVALID,
      mps_frame_decode(&pool, handle, &view));
}

static int test_decode_rejects_total_length_mismatch(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  mps_frame_view_t view = {0U, NULL, 0U};
  uint8_t *frame;

  mps_message_pool_init(&pool);
  if (!mps_message_pool_allocate(&pool, &handle))
  {
    return expect_true("allocate mismatched frame", false);
  }

  frame = mps_message_pool_get_frame(&pool, handle);
  if (frame == NULL)
  {
    return expect_true("get mismatched frame", false);
  }
  frame[0] = 0x4DU;
  frame[1] = 0x50U;
  frame[7] = 0x02U;
  frame[8] = 0x00U;
  if (!mps_message_pool_set_frame_length(&pool, handle, 12U))
  {
    return expect_true("set mismatched frame length", false);
  }

  return expect_decode_result(
      "reject total length mismatch",
      MPS_FRAME_DECODE_LENGTH_INVALID,
      mps_frame_decode(&pool, handle, &view));
}

static int test_decode_rejects_bad_magic(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  mps_frame_view_t view = {0U, NULL, 0U};
  uint8_t *frame;
  uint16_t frame_length;

  if (!prepare_control_led_frame(&pool,
                                 &handle,
                                 &frame,
                                 &frame_length))
  {
    return expect_true("prepare bad-magic frame", false);
  }

  frame[0] = 0x00U;

  return expect_decode_result(
      "reject bad magic",
      MPS_FRAME_DECODE_MAGIC_INVALID,
      mps_frame_decode(&pool, handle, &view));
}

static int test_decode_rejects_bad_crc(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  mps_frame_view_t view = {0U, NULL, 0U};
  uint8_t *frame;
  uint16_t frame_length;

  if (!prepare_control_led_frame(&pool,
                                 &handle,
                                 &frame,
                                 &frame_length))
  {
    return expect_true("prepare bad-CRC frame", false);
  }

  frame[9] ^= 0x01U;

  return expect_decode_result(
      "reject bad CRC",
      MPS_FRAME_DECODE_CRC_MISMATCH,
      mps_frame_decode(&pool, handle, &view));
}

static int test_decode_rejects_unsupported_version(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  mps_frame_view_t view = {0U, NULL, 0U};
  uint8_t *frame;
  uint16_t frame_length;

  if (!prepare_control_led_frame(&pool,
                                 &handle,
                                 &frame,
                                 &frame_length))
  {
    return expect_true("prepare unsupported-version frame", false);
  }

  frame[2] = 0x02U;
  refresh_frame_crc(frame, frame_length);

  return expect_decode_result(
      "reject unsupported version",
      MPS_FRAME_DECODE_VERSION_UNSUPPORTED,
      mps_frame_decode(&pool, handle, &view));
}

static int test_decode_rejects_unsupported_message_type(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  mps_frame_view_t view = {0U, NULL, 0U};
  uint8_t *frame;
  uint16_t frame_length;

  if (!prepare_control_led_frame(&pool,
                                 &handle,
                                 &frame,
                                 &frame_length))
  {
    return expect_true("prepare unsupported-type frame", false);
  }

  frame[3] = 0x02U;
  refresh_frame_crc(frame, frame_length);

  return expect_decode_result(
      "reject unsupported message type",
      MPS_FRAME_DECODE_MESSAGE_TYPE_UNSUPPORTED,
      mps_frame_decode(&pool, handle, &view));
}

static int test_decode_rejects_unsupported_flags(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  mps_frame_view_t view = {0U, NULL, 0U};
  uint8_t *frame;
  uint16_t frame_length;

  if (!prepare_control_led_frame(&pool,
                                 &handle,
                                 &frame,
                                 &frame_length))
  {
    return expect_true("prepare unsupported-flags frame", false);
  }

  frame[4] = 0x01U;
  refresh_frame_crc(frame, frame_length);

  return expect_decode_result(
      "reject unsupported flags",
      MPS_FRAME_DECODE_FLAGS_UNSUPPORTED,
      mps_frame_decode(&pool, handle, &view));
}

static int test_decode_rejects_null_arguments(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t handle = {0U, 0U};
  mps_frame_view_t view = {0U, NULL, 0U};
  uint8_t *frame;
  uint16_t frame_length;
  int failures = 0;

  failures += expect_decode_result(
      "reject null pool",
      MPS_FRAME_DECODE_INVALID_ARGUMENT,
      mps_frame_decode(NULL, handle, &view));

  if (!prepare_control_led_frame(&pool,
                                 &handle,
                                 &frame,
                                 &frame_length))
  {
    return failures + expect_true("prepare null-output frame", false);
  }

  failures += expect_decode_result(
      "reject null output view",
      MPS_FRAME_DECODE_INVALID_ARGUMENT,
      mps_frame_decode(&pool, handle, NULL));

  return failures;
}

static int test_decode_rejects_stale_handle(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  mps_frame_view_t view = {0U, NULL, 0U};

  mps_message_pool_init(&pool);
  if (!mps_message_pool_allocate(&pool, &handle))
  {
    return expect_true("allocate stale decode handle", false);
  }
  if (!mps_message_pool_release(&pool, handle))
  {
    return expect_true("release stale decode handle", false);
  }

  return expect_decode_result(
      "reject stale decode handle",
      MPS_FRAME_DECODE_INVALID_HANDLE,
      mps_frame_decode(&pool, handle, &view));
}

static int test_decode_failure_preserves_output(void)
{
  static const uint8_t sentinel_payload = 0xA5U;
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  mps_frame_view_t view = {0xAAAAU, &sentinel_payload, 0xBBBBU};
  uint8_t *frame;
  uint16_t frame_length;
  int failures = 0;

  if (!prepare_control_led_frame(&pool,
                                 &handle,
                                 &frame,
                                 &frame_length))
  {
    return expect_true("prepare preserved-output frame", false);
  }

  frame[0] = 0x00U;
  failures += expect_decode_result(
      "bad magic for preserved output",
      MPS_FRAME_DECODE_MAGIC_INVALID,
      mps_frame_decode(&pool, handle, &view));
  failures += expect_u16("preserve output topic", 0xAAAAU, view.topic_id);
  failures += expect_true("preserve output payload",
                          view.payload == &sentinel_payload);
  failures += expect_u16("preserve output payload length",
                         0xBBBBU,
                         view.payload_length);

  return failures;
}

static int test_decode_empty_payload(void)
{
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  mps_frame_view_t view = {0U, NULL, 0U};
  int failures = 0;

  mps_message_pool_init(&pool);
  if (!mps_message_pool_allocate(&pool, &handle))
  {
    return expect_true("allocate empty frame for decode", false);
  }
  if (!mps_frame_encode(&pool, handle, 0x0001U, NULL, 0U))
  {
    return expect_true("encode empty frame for decode", false);
  }

  failures += expect_decode_result(
      "decode empty payload",
      MPS_FRAME_DECODE_OK,
      mps_frame_decode(&pool, handle, &view));
  failures += expect_u16("decoded empty payload length",
                         0U,
                         view.payload_length);
  failures += expect_true("decoded empty payload address",
                          view.payload != NULL);

  return failures;
}

static int test_decode_maximum_payload(void)
{
  uint8_t payload[256];
  mps_message_pool_t pool;
  mps_message_handle_t handle;
  mps_frame_view_t view = {0U, NULL, 0U};
  int failures = 0;

  for (uint16_t i = 0U; i < sizeof(payload); i++)
  {
    payload[i] = (uint8_t)(255U - i);
  }

  mps_message_pool_init(&pool);
  if (!mps_message_pool_allocate(&pool, &handle))
  {
    return expect_true("allocate maximum frame for decode", false);
  }
  if (!mps_frame_encode(&pool,
                        handle,
                        0x1234U,
                        payload,
                        sizeof(payload)))
  {
    return expect_true("encode maximum frame for decode", false);
  }

  failures += expect_decode_result(
      "decode maximum payload",
      MPS_FRAME_DECODE_OK,
      mps_frame_decode(&pool, handle, &view));
  failures += expect_u16("decoded maximum topic", 0x1234U, view.topic_id);
  failures += expect_u16("decoded maximum payload length",
                         256U,
                         view.payload_length);
  failures += expect_true("decoded maximum payload address",
                          view.payload != NULL);
  if (view.payload != NULL)
  {
    failures += expect_bytes("decoded maximum payload bytes",
                             payload,
                             view.payload,
                             sizeof(payload));
  }

  return failures;
}

static int test_decode_bytes_control_led_on(void)
{
  static const uint8_t frame[] = {
      0x4DU, 0x50U,
      0x01U, 0x01U, 0x00U,
      0x01U, 0x00U,
      0x01U, 0x00U,
      0x01U,
      0xCDU, 0x65U
  };
  mps_frame_view_t view = {0U, NULL, 0U};
  int failures = 0;

  failures += expect_decode_result(
      "decode raw control/led=1 bytes",
      MPS_FRAME_DECODE_OK,
      mps_frame_decode_bytes(frame, sizeof(frame), &view));
  failures += expect_u16("raw decoded topic", 0x0001U, view.topic_id);
  failures += expect_u16("raw decoded payload length", 1U, view.payload_length);
  failures += expect_true("raw decoded payload address", view.payload == &frame[9]);
  if (view.payload != NULL)
  {
    failures += expect_u16("raw decoded payload value", 1U, view.payload[0]);
  }

  return failures;
}

static int test_decode_bytes_rejects_invalid_arguments(void)
{
  static const uint8_t frame[12] = {0U};
  mps_frame_view_t view = {0U, NULL, 0U};
  int failures = 0;

  failures += expect_decode_result(
      "reject null raw frame",
      MPS_FRAME_DECODE_INVALID_ARGUMENT,
      mps_frame_decode_bytes(NULL, sizeof(frame), &view));
  failures += expect_decode_result(
      "reject null raw output view",
      MPS_FRAME_DECODE_INVALID_ARGUMENT,
      mps_frame_decode_bytes(frame, sizeof(frame), NULL));

  return failures;
}

int main(void)
{
  int failures = 0;

  failures += test_encode_control_led_on();
  failures += test_encode_empty_payload();
  failures += test_encode_maximum_payload();
  failures += test_reject_invalid_topic();
  failures += test_reject_oversized_payload();
  failures += test_decode_control_led_on();
  failures += test_decode_rejects_short_frame();
  failures += test_decode_rejects_oversized_payload_length();
  failures += test_decode_rejects_total_length_mismatch();
  failures += test_decode_rejects_bad_magic();
  failures += test_decode_rejects_bad_crc();
  failures += test_decode_rejects_unsupported_version();
  failures += test_decode_rejects_unsupported_message_type();
  failures += test_decode_rejects_unsupported_flags();
  failures += test_decode_rejects_null_arguments();
  failures += test_decode_rejects_stale_handle();
  failures += test_decode_failure_preserves_output();
  failures += test_decode_empty_payload();
  failures += test_decode_maximum_payload();
  failures += test_decode_bytes_control_led_on();
  failures += test_decode_bytes_rejects_invalid_arguments();

  if (failures != 0)
  {
    fprintf(stderr, "%d business-frame test(s) failed.\n", failures);
    return 1;
  }

  puts("All business-frame tests passed.");
  return 0;
}
