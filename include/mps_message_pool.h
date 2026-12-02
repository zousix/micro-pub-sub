#ifndef MPS_MESSAGE_POOL_H
#define MPS_MESSAGE_POOL_H

#include <stdbool.h>
#include <stdint.h>

#define MPS_MESSAGE_POOL_CAPACITY 16U       //消息池固定块数
#define MPS_MESSAGE_MAX_FRAME_SIZE 267U     //单个业务帧最大字节数

typedef struct
{
  uint16_t index;       //消息块下标
  uint16_t generation;  //分配代数，用于拒绝陈旧句柄
} mps_message_handle_t; //消息池句柄

typedef struct
{
  uint16_t generation;                          //当前分配代数
  uint16_t ref_count;                           //当前使用权数量
  uint16_t frame_length;                        //frame[] 中的有效字节数
  bool in_use;                                  //消息块是否已分配
  uint8_t frame[MPS_MESSAGE_MAX_FRAME_SIZE];    //业务帧字节缓冲区
} mps_message_block_t;                          //消息池内部块

typedef struct
{
  uint16_t used_count;                 //当前占用块数
  uint16_t peak_used_count;            //历史峰值块数
  uint32_t allocation_failure_count;   //分配失败次数
  uint32_t retain_failure_count;       //retain 失败次数
  uint32_t release_failure_count;      //release 失败次数
} mps_message_pool_stats_t;             //消息池运行统计

typedef struct
{
  mps_message_block_t blocks[MPS_MESSAGE_POOL_CAPACITY]; //固定消息块数组
  mps_message_pool_stats_t stats;                       //运行统计
} mps_message_pool_t;                                   //静态消息池

//STM32构建定义MPS_MESSAGE_POOL_FREERTOS时，管理操作由任务级短临界区保护。
//禁止从ISR调用；返回的帧指针仍要求调用者持有有效引用，发布后共享帧只读。
//PC单线程无内部锁；Linux继续由pthread包装保护管理操作。

//仅在消息池投入使用前调用；重新初始化会使现有句柄失效。
void mps_message_pool_init(mps_message_pool_t *pool);

//pool/out_handle 必须非空；成功时初始引用计数为 1。
bool mps_message_pool_allocate(mps_message_pool_t *pool,
                               mps_message_handle_t *out_handle);

//为有效句柄增加一个使用权。
bool mps_message_pool_retain(mps_message_pool_t *pool,
                             mps_message_handle_t handle);

//句柄无效时返回 NULL；返回的指针仅在引用有效期内使用。
uint8_t *mps_message_pool_get_frame(mps_message_pool_t *pool,
                                    mps_message_handle_t handle);

//仅接受 0～MPS_MESSAGE_MAX_FRAME_SIZE；失败时保留原长度。
bool mps_message_pool_set_frame_length(mps_message_pool_t *pool,
                                       mps_message_handle_t handle,
                                       uint16_t frame_length);

//成功时写入 out_frame_length；失败时不修改输出值。
bool mps_message_pool_get_frame_length(mps_message_pool_t *pool,
                                       mps_message_handle_t handle,
                                       uint16_t *out_frame_length);

//将当前统计复制为快照；pool/out_stats 必须非空。
void mps_message_pool_get_stats(const mps_message_pool_t *pool,
                                mps_message_pool_stats_t *out_stats);

//最后一个引用释放时回收块，但不清零 frame 中的旧字节。
bool mps_message_pool_release(mps_message_pool_t *pool,
                              mps_message_handle_t handle);

#endif
