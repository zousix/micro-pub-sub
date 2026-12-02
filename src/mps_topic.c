#include "mps_topic.h"

#include <stddef.h>

//全部 Topic 元数据保存在只读静态表中，运行时不使用动态内存。
static const mps_topic_t mps_topics[] = {
    {0x0001, "control/led", MPS_TOPIC_LINUX_TO_STM32,
     1, 1, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_HIGH, false},
    {0x0002, "state/led", MPS_TOPIC_STM32_TO_LINUX,
     1, 1, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_HIGH, true},
    {0x0003, "sensor/temperature", MPS_TOPIC_STM32_TO_LINUX,
     4, 4, MPS_TOPIC_BEST_EFFORT, MPS_TOPIC_PRIORITY_MEDIUM, true},
    {0x0004, "log/debug", MPS_TOPIC_STM32_TO_LINUX,
     1, 128, MPS_TOPIC_BEST_EFFORT, MPS_TOPIC_PRIORITY_LOW, false},
    {0x0005, "log/error", MPS_TOPIC_STM32_TO_LINUX,
     4, 128, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_MEDIUM, false},
    {0x0006, "system/fault", MPS_TOPIC_STM32_TO_LINUX,
     1, 1, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_HIGH, true},
    {0x0007, "ota/start", MPS_TOPIC_LINUX_TO_STM32,
     16, 16, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_HIGH, false},
    {0x0008, "ota/data", MPS_TOPIC_LINUX_TO_STM32,
     9, 256, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_HIGH, false},
    {0x0009, "ota/end", MPS_TOPIC_LINUX_TO_STM32,
     4, 4, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_HIGH, false},
    {0x000A, "ota/status", MPS_TOPIC_STM32_TO_LINUX,
     12, 12, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_HIGH, true},
    {0x000B, "ota/cancel", MPS_TOPIC_LINUX_TO_STM32,
     4, 4, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_HIGH, false},
    {0x000C, "system/boot", MPS_TOPIC_STM32_TO_LINUX,
     12, 12, MPS_TOPIC_RELIABLE, MPS_TOPIC_PRIORITY_MEDIUM, true}
};

//按 ID 顺序查找固定 Topic 表，未知 ID 不猜测也不创建新表项。
const mps_topic_t *mps_topic_find(uint16_t topic_id)
{
  //固定目录只有 12 项，顺序查找保持实现简单可验证。
  for (size_t i = 0; i < sizeof(mps_topics) / sizeof(mps_topics[0]); i++)
  {
    if (mps_topics[i].id == topic_id) return &mps_topics[i];
  }

  return NULL;
}

//检查 Payload 字节数是否在 Topic 允许的范围内。
bool mps_topic_payload_length_valid(const mps_topic_t *topic,
                                    uint16_t payload_length)
{
  if (topic == NULL) return false;
  if (payload_length < topic->min_payload_length) return false;
  if (payload_length > topic->max_payload_length) return false;

  return true;
}

//检查本次传输方向是否符合 Topic 的规定。
bool mps_topic_direction_valid(const mps_topic_t *topic,
                               mps_topic_direction_t direction)
{
  if (topic == NULL) return false;

  return topic->direction == direction;
}

//按 Topic ID、Payload 长度和传输方向执行统一校验。
mps_topic_validate_result_t mps_topic_validate(
    uint16_t topic_id,
    uint16_t payload_length,
    mps_topic_direction_t direction)
{
  const mps_topic_t *topic = mps_topic_find(topic_id);

  if (topic == NULL) return MPS_TOPIC_VALIDATE_NOT_FOUND;
  if (!mps_topic_payload_length_valid(topic, payload_length))
    return MPS_TOPIC_VALIDATE_LENGTH_INVALID;
  if (!mps_topic_direction_valid(topic, direction))
    return MPS_TOPIC_VALIDATE_DIRECTION_INVALID;

  return MPS_TOPIC_VALIDATE_OK;
}
