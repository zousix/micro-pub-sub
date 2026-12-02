#ifndef MPS_RETAIN_H
#define MPS_RETAIN_H

#include "mps_message_pool.h"

#include <stdbool.h>
#include <stdint.h>

#define MPS_RETAIN_CAPACITY 8U //最多保存的 Retained Topic 数

typedef struct
{
  uint16_t topic_id;           //保留消息所属的 Topic ID
  mps_message_handle_t handle; //该 Topic 最新消息的句柄
  bool occupied;               //当前表项是否有效
} mps_retain_entry_t;          //单个 Retained Topic 表项

typedef struct
{
  mps_retain_entry_t entries[MPS_RETAIN_CAPACITY]; //固定容量保留消息表
} mps_retain_t;                                  //Retained Message 管理器

//STM32构建定义MPS_RETAIN_FREERTOS时，set/get使用任务级短临界区，禁止从ISR调用。
//PC单线程无内部锁；Linux共享Retain表时仍需平台同步。直接读取表项也需同步。

//仅在Retain表投入使用前初始化，不得与set/get并发。
void mps_retain_init(mps_retain_t *retain);

//保存或替换 Topic 的最新消息，成功时 Retain 持有一个引用。
bool mps_retain_set(mps_retain_t *retain, mps_message_pool_t *pool, uint16_t topic_id, mps_message_handle_t handle);

//取得 Topic 的保留消息，成功时为调用者增加一个引用。
bool mps_retain_get(const mps_retain_t *retain, mps_message_pool_t *pool, uint16_t topic_id, mps_message_handle_t *out_handle);

#endif
