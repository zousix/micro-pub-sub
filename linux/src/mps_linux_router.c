#include "mps_linux_router.h"
#include "mps_frame.h"
#include "mps_topic.h"

#include <errno.h>
#include <stddef.h>
#include <stdio.h>

//Router处理一条发布消息：解码、校验、按优先级移交。
//返回true表示引用已移交或释放；队满返回false，引用仍由调用者持有并重试。
bool mps_linux_router_route_published(mps_linux_context_t *context, mps_message_handle_t handle)
{
  mps_frame_view_t frame_view;             //指向消息块内部Payload的只读视图
  mps_frame_decode_result_t decode_result; //业务帧格式、长度和CRC校验结果
  mps_topic_validate_result_t topic_result;//Topic存在性、长度和方向校验结果
  const mps_topic_t *topic;                //提供发送优先级的只读Topic目录项

  //解码失败时结束当前消息的生命周期。
  decode_result = mps_frame_decode(&context->message_pool.pool, handle, &frame_view);
  if (decode_result != MPS_FRAME_DECODE_OK)
  {
    (void)mps_linux_message_pool_release(&context->message_pool, handle);
    return true;
  }

  //Application发布队列只接受Linux发往STM32的合法Topic和Payload长度。
  topic_result = mps_topic_validate(frame_view.topic_id, frame_view.payload_length, MPS_TOPIC_LINUX_TO_STM32);
  if (topic_result != MPS_TOPIC_VALIDATE_OK)
  {
    (void)mps_linux_message_pool_release(&context->message_pool, handle);
    return true;
  }

  //control/led长度已经校验为1字节，业务值只允许0或1。
  if (frame_view.topic_id == 0x0001 && frame_view.payload[0] > 1)
  {
    (void)mps_linux_message_pool_release(&context->message_pool, handle);
    return true;
  }

  //取得Topic目录项，使用其优先级选择High、Medium或Low发送队列。
  topic = mps_topic_find(frame_view.topic_id);
  if (topic == NULL)
  {
    (void)mps_linux_message_pool_release(&context->message_pool, handle);
    return true;
  }

  if (mps_linux_qos_queue_try_push(&context->spi_tx_queue, topic->priority, handle) < 0)
  {
    //队满时保留合法消息的原引用，Router入口下一轮先重试这一条。
    if (errno == EAGAIN) return false;

    //停止或其他同步错误时结束本引用；停止不重复打印错误。
    if (errno != ECANCELED) perror("Router SPI queue push");
    (void)mps_linux_message_pool_release(&context->message_pool, handle);
    return true;
  }

  //成功后引用归spi_tx_queue所有，调用者不再使用或释放它。
  return true;
}

//Router处理一条STM32消息：解码、校验，再移交给Application。
//调用后本函数负责结束传入引用：成功移交给业务队列，失败则释放。
void mps_linux_router_route_received(mps_linux_context_t *context, mps_message_handle_t handle)
{
  mps_frame_view_t frame_view;             //指向消息块内部Payload的只读视图
  mps_frame_decode_result_t decode_result; //业务帧格式、长度和CRC校验结果
  mps_topic_validate_result_t topic_result;//Topic存在性、长度和方向校验结果

  decode_result = mps_frame_decode(&context->message_pool.pool, handle, &frame_view);
  if (decode_result != MPS_FRAME_DECODE_OK)
  {
    (void)mps_linux_message_pool_release(&context->message_pool, handle);
    return;
  }

  //SPI接收队列只接受目录中规定为STM32到Linux的Topic。
  topic_result = mps_topic_validate(frame_view.topic_id, frame_view.payload_length, MPS_TOPIC_STM32_TO_LINUX);
  if (topic_result != MPS_TOPIC_VALIDATE_OK)
  {
    (void)mps_linux_message_pool_release(&context->message_pool, handle);
    return;
  }

  //state/led长度已经校验为1字节，实际状态只允许0或1。
  if (frame_view.topic_id == 0x0002 && frame_view.payload[0] > 1)
  {
    (void)mps_linux_message_pool_release(&context->message_pool, handle);
    return;
  }

  if (mps_linux_queue_try_push(&context->application_queue, handle) < 0)
  {
    //当前队满或停止时报告并释放引用；后续完善状态保留和背压策略。
    perror("Application queue push");
    (void)mps_linux_message_pool_release(&context->message_pool, handle);
    return;
  }

  //成功后引用归application_queue所有，Router不再使用或释放它。
}
