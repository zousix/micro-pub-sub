#include "mps_topic.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct
{
  uint16_t id;
  const char *path;
  mps_topic_direction_t direction;
  uint16_t min_length;
  uint16_t max_length;
  mps_topic_qos_t qos;
  mps_topic_priority_t priority;
  bool retain;
} expected_topic_t;

static const expected_topic_t expected_topics[] = {
    {0x0001U, "control/led", MPS_TOPIC_LINUX_TO_STM32,
     1U, 1U, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_HIGH, false},
    {0x0002U, "state/led", MPS_TOPIC_STM32_TO_LINUX,
     1U, 1U, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_HIGH, true},
    {0x0003U, "sensor/temperature", MPS_TOPIC_STM32_TO_LINUX,
     4U, 4U, MPS_TOPIC_BEST_EFFORT, MPS_TOPIC_PRIORITY_MEDIUM, true},
    {0x0004U, "log/debug", MPS_TOPIC_STM32_TO_LINUX,
     1U, 128U, MPS_TOPIC_BEST_EFFORT, MPS_TOPIC_PRIORITY_LOW, false},
    {0x0005U, "log/error", MPS_TOPIC_STM32_TO_LINUX,
     4U, 128U, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_MEDIUM, false},
    {0x0006U, "system/fault", MPS_TOPIC_STM32_TO_LINUX,
     1U, 1U, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_HIGH, true},
    {0x0007U, "ota/start", MPS_TOPIC_LINUX_TO_STM32,
     16U, 16U, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_HIGH, false},
    {0x0008U, "ota/data", MPS_TOPIC_LINUX_TO_STM32,
     9U, 256U, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_HIGH, false},
    {0x0009U, "ota/end", MPS_TOPIC_LINUX_TO_STM32,
     4U, 4U, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_HIGH, false},
    {0x000AU, "ota/status", MPS_TOPIC_STM32_TO_LINUX,
     12U, 12U, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_HIGH, true},
    {0x000BU, "ota/cancel", MPS_TOPIC_LINUX_TO_STM32,
     4U, 4U, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_HIGH, false},
    {0x000CU, "system/boot", MPS_TOPIC_STM32_TO_LINUX,
     12U, 12U, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_MEDIUM, true}
};

static int test_all_catalog_entries(void)
{
  int failures = 0;

  for (size_t i = 0U;
       i < sizeof(expected_topics) / sizeof(expected_topics[0]);
       i++)
  {
    const expected_topic_t *expected = &expected_topics[i];
    const mps_topic_t *actual = mps_topic_find(expected->id);

    if (actual == NULL)
    {
      fprintf(stderr, "topic 0x%04X was not found\n", expected->id);
      failures++;
      continue;
    }

    if (actual->id != expected->id
        || strcmp(actual->path, expected->path) != 0
        || actual->direction != expected->direction
        || actual->min_payload_length != expected->min_length
        || actual->max_payload_length != expected->max_length
        || actual->qos != expected->qos
        || actual->priority != expected->priority
        || actual->retain != expected->retain)
    {
      fprintf(stderr, "topic 0x%04X metadata differs\n", expected->id);
      failures++;
    }
  }

  return failures;
}

static int test_unknown_topics(void)
{
  int failures = 0;

  if (mps_topic_find(0x0000U) != NULL)
  {
    fprintf(stderr, "reserved topic zero was found\n");
    failures++;
  }
  if (mps_topic_find(0x9999U) != NULL)
  {
    fprintf(stderr, "unknown topic was found\n");
    failures++;
  }

  return failures;
}

static int test_payload_length_validation(void)
{
  int failures = 0;
  const mps_topic_t *topic = mps_topic_find(0x0004U);

  if (topic == NULL
      || !mps_topic_payload_length_valid(topic, 1U)
      || !mps_topic_payload_length_valid(topic, 128U)
      || mps_topic_payload_length_valid(topic, 0U)
      || mps_topic_payload_length_valid(topic, 129U)
      || mps_topic_payload_length_valid(NULL, 1U))
  {
    fprintf(stderr, "payload length validation failed\n");
    failures++;
  }

  return failures;
}

static int test_direction_validation(void)
{
  int failures = 0;
  const mps_topic_t *topic = mps_topic_find(0x0001U);

  if (topic == NULL
      || !mps_topic_direction_valid(topic, MPS_TOPIC_LINUX_TO_STM32)
      || mps_topic_direction_valid(topic, MPS_TOPIC_STM32_TO_LINUX)
      || mps_topic_direction_valid(NULL, MPS_TOPIC_LINUX_TO_STM32))
  {
    fprintf(stderr, "direction validation failed\n");
    failures++;
  }

  return failures;
}

static int test_topic_validation(void)
{
  int failures = 0;

  if (mps_topic_validate(0x0003U, 4U, MPS_TOPIC_STM32_TO_LINUX)
          != MPS_TOPIC_VALIDATE_OK
      || mps_topic_validate(0x9999U, 4U, MPS_TOPIC_STM32_TO_LINUX)
          != MPS_TOPIC_VALIDATE_NOT_FOUND
      || mps_topic_validate(0x0003U, 3U, MPS_TOPIC_STM32_TO_LINUX)
          != MPS_TOPIC_VALIDATE_LENGTH_INVALID
      || mps_topic_validate(0x0003U, 4U, MPS_TOPIC_LINUX_TO_STM32)
          != MPS_TOPIC_VALIDATE_DIRECTION_INVALID)
  {
    fprintf(stderr, "unified topic validation failed\n");
    failures++;
  }

  return failures;
}

int main(void)
{
  int failures = 0;

  failures += test_all_catalog_entries();
  failures += test_unknown_topics();
  failures += test_payload_length_validation();
  failures += test_direction_validation();
  failures += test_topic_validation();

  if (failures != 0)
  {
    fprintf(stderr, "%d topic test(s) failed.\n", failures);
    return 1;
  }

  puts("All topic tests passed.");
  return 0;
}
