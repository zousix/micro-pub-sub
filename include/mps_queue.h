#ifndef MPS_QUEUE_H
#define MPS_QUEUE_H

#include "mps_message_pool.h"

#include <stdbool.h>
#include <stdint.h>

#define MPS_QUEUE_CAPACITY 8U //单个队列最多保存的消息句柄数

typedef struct
{
  mps_message_handle_t items[MPS_QUEUE_CAPACITY]; //保存排队消息的句柄
  uint16_t head;                                  //下一个出队位置
  uint16_t tail;                                  //下一个入队位置
  uint16_t count;                                 //当前排队的消息数
  uint16_t peak_count;                            //启动以来最多排队的消息数
} mps_queue_t;                                    //固定容量环形句柄队列

//STM32构建定义MPS_QUEUE_FREERTOS时，push/pop使用任务级短临界区，禁止从ISR调用。
//PC单线程无内部锁；Linux由pthread包装保护。直接读取队列字段仍需同步。

//仅在队列投入使用前初始化；不得与正在执行的push/pop并发。
void mps_queue_init(mps_queue_t *queue);

//将消息句柄放入队尾，队列为空指针或已满时返回 false。
bool mps_queue_push(mps_queue_t *queue, mps_message_handle_t handle);

//从队首取出消息句柄，参数无效或队列为空时返回 false。
bool mps_queue_pop(mps_queue_t *queue, mps_message_handle_t *out_handle);

#endif
