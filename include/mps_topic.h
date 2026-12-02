#ifndef MPS_TOPIC_H
#define MPS_TOPIC_H

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
  MPS_TOPIC_LINUX_TO_STM32, //Linux 发送到 STM32
  MPS_TOPIC_STM32_TO_LINUX  //STM32 发送到 Linux
} mps_topic_direction_t;    //Topic 允许的传输方向

typedef enum
{
  MPS_TOPIC_BEST_EFFORT, //只发送一次，不等待 ACK
  MPS_TOPIC_RELIABLE     //需要 ACK、重传和去重
} mps_topic_qos_t;       //Topic 可靠性等级

typedef enum
{
  MPS_TOPIC_PRIORITY_LOW,    //低优先级
  MPS_TOPIC_PRIORITY_MEDIUM, //中优先级
  MPS_TOPIC_PRIORITY_HIGH    //高优先级
} mps_topic_priority_t;      //Topic 队列优先级

typedef enum
{
  MPS_TOPIC_VALIDATE_OK,                //Topic 规则校验成功
  MPS_TOPIC_VALIDATE_NOT_FOUND,         //Topic ID 不存在
  MPS_TOPIC_VALIDATE_LENGTH_INVALID,    //Payload 长度不合法
  MPS_TOPIC_VALIDATE_DIRECTION_INVALID  //传输方向不合法
} mps_topic_validate_result_t;           //Topic 统一校验结果

typedef struct
{
  uint16_t id;                       //线路 Topic 编号
  const char *path;                  //便于日志和调试的静态路径
  mps_topic_direction_t direction;   //允许的传输方向
  uint16_t min_payload_length;       //Payload 最小字节数
  uint16_t max_payload_length;       //Payload 最大字节数
  mps_topic_qos_t qos;               //可靠性等级
  mps_topic_priority_t priority;     //队列优先级
  bool retain;                       //是否保留最后一条消息
} mps_topic_t;                       //静态 Topic 目录项

//按 Topic ID 查找静态目录，未知或保留 ID 返回 NULL。
const mps_topic_t *mps_topic_find(uint16_t topic_id);

//检查 Payload 字节数是否在 Topic 允许的范围内。
bool mps_topic_payload_length_valid(const mps_topic_t *topic,
                                    uint16_t payload_length);

//检查本次传输方向是否符合 Topic 的规定。
bool mps_topic_direction_valid(const mps_topic_t *topic,
                               mps_topic_direction_t direction);

//按 Topic ID、Payload 长度和传输方向执行统一校验。
mps_topic_validate_result_t mps_topic_validate(
    uint16_t topic_id,
    uint16_t payload_length,
    mps_topic_direction_t direction);

#endif
