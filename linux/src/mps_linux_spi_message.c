#include "mps_linux_spi_message.h"
#include "mps_frame.h"
#include "mps_topic.h"

#include <errno.h>
#include <stddef.h>
#include <string.h>

//SPI准备一条待发消息：取得帧地址和长度，再查询Topic的QoS。
//本函数只填写发送参数，调用者仍持有handle，负责后续释放。
bool mps_linux_spi_prepare_tx_frame(mps_linux_context_t *context, mps_message_handle_t handle, uint8_t **out_frame, uint16_t *out_length, bool *out_reliable)
{
  mps_frame_view_t frame_view; //解码视图，用于取得Topic编号
  const mps_topic_t *topic;    //提供Reliable或Best Effort属性的目录项

  *out_frame = mps_message_pool_get_frame(&context->message_pool.pool, handle);
  if (*out_frame == NULL) return false;

  if (!mps_message_pool_get_frame_length(&context->message_pool.pool, handle, out_length)) return false;
  if (mps_frame_decode(&context->message_pool.pool, handle, &frame_view) != MPS_FRAME_DECODE_OK) return false;

  topic = mps_topic_find(frame_view.topic_id);
  if (topic == NULL) return false;

  *out_reliable = topic->qos == MPS_TOPIC_RELIABLE;
  return true;
}

//SPI接收移交：申请消息 → 复制完整帧 → 入router_rx_queue。
bool mps_linux_spi_handoff_received_frame(mps_linux_context_t *context, uint16_t rx_length)
{
  mps_message_handle_t handle; //当前函数申请并持有的新消息引用
  uint8_t *frame;              //新消息块frame[]的地址
  int result;                 //检查队列停止状态时的加锁结果
  int saved_errno;            //释放引用前保存的入队错误原因
  bool stopped;               //锁内取得的接收队列停止状态快照

  if (context == NULL || rx_length == 0 || rx_length > MPS_MESSAGE_MAX_FRAME_SIZE)
  {
    errno = EINVAL;
    return false;
  }

  //池耗尽时也检查停止状态，避免退出期间永远重试分配。
  result = pthread_mutex_lock(&context->router_rx_queue.mutex);
  if (result != 0)
  {
    errno = result;
    return false;
  }
  stopped = context->router_rx_queue.stopped;
  (void)pthread_mutex_unlock(&context->router_rx_queue.mutex);
  if (stopped)
  {
    errno = ECANCELED;
    return false;
  }

  if (mps_linux_message_pool_allocate(&context->message_pool, &handle) < 0) return false;

  frame = mps_message_pool_get_frame(&context->message_pool.pool, handle);
  if (frame == NULL)
  {
    (void)mps_linux_message_pool_release(&context->message_pool, handle);
    errno = EINVAL;
    return false;
  }

  //只复制有效业务帧，下一次SPI交换不再影响这个独立副本。
  memcpy(frame, context->transport.payload_rx, rx_length);

  if (!mps_message_pool_set_frame_length(&context->message_pool.pool, handle, rx_length))
  {
    (void)mps_linux_message_pool_release(&context->message_pool, handle);
    errno = EINVAL;
    return false;
  }

  if (mps_linux_queue_try_push(&context->router_rx_queue, handle) < 0)
  {
    saved_errno = errno;
    (void)mps_linux_message_pool_release(&context->message_pool, handle);
    errno = saved_errno;
    return false;
  }

  //成功后引用归router_rx_queue所有，当前函数不再使用或释放handle。
  return true;
}
