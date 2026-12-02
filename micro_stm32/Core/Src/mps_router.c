#include "mps_router.h"
#include "mps_frame.h"
#include "mps_topic.h"
#include "FreeRTOS.h"
#include "task.h"

#include <stddef.h>

//绑定共享消息池，并把接收、业务、发送队列和Retain表恢复为空状态。
void mps_router_init(mps_router_t *router, mps_message_pool_t *pool)
{
  if (router == NULL || pool == NULL) return;

  router->pool = pool;
  mps_queue_init(&router->rx_queue);
  mps_queue_init(&router->control_queue);
  mps_queue_init(&router->ota_queue);
  router->pending_control_ready = false;
  router->pending_ota_ready = false;
  mps_qos_queue_init(&router->tx_queue);
  mps_retain_init(&router->retain);
}

//接收Transport移交的唯一引用；成功入队后调用者不再使用该handle。
bool mps_router_enqueue_received(mps_router_t *router, mps_message_handle_t handle)
{
  if (router == NULL || router->pool == NULL) return false;

  //拒绝已经释放、generation不匹配或不属于当前消息池的句柄。
  if (mps_message_pool_get_frame(router->pool, handle) == NULL)
  {
    return false;
  }

  return mps_queue_push(&router->rx_queue, handle);
}

//每次最多移交一条命令或处理一条接收消息；队满时保留命令，不丢弃、不越序。
void mps_router_process(mps_router_t *router)
{
  mps_message_handle_t handle;                 //当前从rx_queue取出的消息句柄
  mps_frame_view_t frame_view;                 //指向消息块内部Payload的零复制视图
  mps_frame_decode_result_t decode_result;     //业务帧格式和CRC校验结果
  mps_topic_validate_result_t topic_result;    //Topic存在性、长度和方向校验结果

  if (router == NULL || router->pool == NULL) return;

  //先移交已有命令，保持FIFO顺序；本轮不消费后面的接收消息。
  if (router->pending_control_ready)
  {
    if (mps_queue_push(&router->control_queue, router->pending_control))
    {
      //成功后原引用归Control队列，Router不再持有。
      router->pending_control_ready = false;
    }
    return;
  }

  //OTA队满时先重试原消息，成功移交前不取后面的接收消息。
  if (router->pending_ota_ready)
  {
    if (mps_queue_push(&router->ota_queue, router->pending_ota))
    {
      router->pending_ota_ready = false;
    }
    return;
  }

  //队列为空表示当前没有接收消息需要处理。
  if (!mps_queue_pop(&router->rx_queue, &handle))
  {
    return;
  }

  //出队后Router持有该引用；校验失败释放，合法命令遇到队满则保留。
  decode_result = mps_frame_decode(router->pool, handle, &frame_view);
  if (decode_result != MPS_FRAME_DECODE_OK)
  {
    mps_message_pool_release(router->pool, handle);
    return;
  }

  //STM32接收侧只允许目录中标记为Linux到STM32的Topic。
  topic_result = mps_topic_validate(frame_view.topic_id,frame_view.payload_length,MPS_TOPIC_LINUX_TO_STM32);
  if (topic_result != MPS_TOPIC_VALIDATE_OK)
  {
    mps_message_pool_release(router->pool, handle);
    return;
  }

  //control/led的Payload固定为1字节，且业务值只能是0或1。
  if (frame_view.topic_id == 0x0001)
  {
    if (frame_view.payload[0] > 1)
    {
      mps_message_pool_release(router->pool, handle);
      return;
    }

    //成功后引用归Control队列；队列满则由Router继续持有，下一轮重试。
    if (!mps_queue_push(&router->control_queue, handle))
    {
      router->pending_control = handle;
      router->pending_control_ready = true;
    }
    return;
  }

  //OTA只移交消息引用；实际Flash操作由后续处理者在SPI安全窗口执行。
  if (frame_view.topic_id == 0x0007 ||
      frame_view.topic_id == 0x0008 ||
      frame_view.topic_id == 0x0009 ||
      frame_view.topic_id == 0x000B)
  {
    if (!mps_queue_push(&router->ota_queue, handle))
    {
      router->pending_ota = handle;
      router->pending_ota_ready = true;
    }
    return;
  }

  //其他合法接收Topic尚未接入业务队列，当前释放以避免消息池泄漏。
  mps_message_pool_release(router->pool, handle);
}

//Control按FIFO顺序取得一条control/led消息；成功后唯一引用移交给调用者。
bool mps_router_take_control(mps_router_t *router, mps_message_handle_t *out_handle)
{
  if (router == NULL || router->pool == NULL || out_handle == NULL) return false;

  return mps_queue_pop(&router->control_queue, out_handle);
}

//取出后的消息先由本函数持有；解码成功再把引用和只读视图一起交给调用者。
bool mps_router_take_ota(mps_router_t *router, mps_message_handle_t *out_handle, mps_frame_view_t *out_view)
{
  if (router == NULL || router->pool == NULL || out_handle == NULL || out_view == NULL)
  {
    return false;
  }

  mps_message_handle_t handle;
  mps_frame_view_t frame_view;

  if (!mps_queue_pop(&router->ota_queue, &handle))
  {
    return false;
  }

  if (mps_frame_decode(router->pool, handle, &frame_view) != MPS_FRAME_DECODE_OK)
  {
    mps_message_pool_release(router->pool, handle);
    return false;
  }

  *out_handle = handle;
  *out_view = frame_view;
  return true;
}

void mps_router_clear_received(mps_router_t *router)
{
  if (router == NULL || router->pool == NULL) return;
  mps_message_handle_t handle;
  taskENTER_CRITICAL();
  while (mps_queue_pop(&router->rx_queue, &handle)) mps_message_pool_release(router->pool, handle);
  while (mps_queue_pop(&router->ota_queue, &handle)) mps_message_pool_release(router->pool, handle);
  while (mps_queue_pop(&router->control_queue, &handle)) mps_message_pool_release(router->pool, handle);
  if (router->pending_control_ready) mps_message_pool_release(router->pool, router->pending_control);
  if (router->pending_ota_ready) mps_message_pool_release(router->pool, router->pending_ota);
  router->pending_control_ready = false;
  router->pending_ota_ready = false;
  taskEXIT_CRITICAL();
}

//LED状态和温度各保留一条尚未被Transport取走的消息；待确认的Transport副本不变。
static bool enqueue_latest_state(mps_router_t *router, uint16_t topic_id, mps_message_handle_t handle)
{
  mps_queue_t *queue = topic_id == 0x0002 ? &router->tx_queue.high : &router->tx_queue.medium; //LED为High，温度为Medium
  mps_message_handle_t old_handle; //当前检查的排队消息引用
  mps_frame_view_t view; //查看旧消息所属Topic
  uint16_t position; //环形队列中的实际数组位置
  bool pushed; //没有旧温度时的普通入队结果

  taskENTER_CRITICAL();

  for (uint16_t i = 0; i < queue->count; i++)
  {
    position = (queue->head + i) % MPS_QUEUE_CAPACITY;
    old_handle = queue->items[position];

    if (mps_frame_decode(router->pool, old_handle, &view) != MPS_FRAME_DECODE_OK)
    {
      continue;
    }

    if (view.topic_id == topic_id)
    {
      if (!mps_message_pool_release(router->pool, old_handle))
      {
        taskEXIT_CRITICAL();
        return false;
      }

      queue->items[position] = handle;

      taskEXIT_CRITICAL();
      return true;
    }
  }

  pushed = mps_queue_push(queue, handle);

  taskEXIT_CRITICAL();
  return pushed;
}

//把STM32业务Payload编码为完整帧，更新Retain后按Topic优先级进入发送队列。
bool mps_router_publish(mps_router_t *router, uint16_t topic_id, const uint8_t *payload, uint16_t payload_length)
{
  const mps_topic_t *topic;                 //校验成功后的只读Topic目录项
  mps_topic_validate_result_t topic_result; //STM32到Linux方向和Payload长度校验结果
  mps_message_handle_t handle;              //当前新发布消息的唯一原始引用
  bool queued;                            //本轮消息是否成功移交发送队列

  if (router == NULL || router->pool == NULL) return false;
  if (payload_length > 0 && payload == NULL) return false;

  //业务层不能通过发布入口发送方向错误、未知或长度非法的Topic。
  topic_result = mps_topic_validate(topic_id,payload_length,MPS_TOPIC_STM32_TO_LINUX);
  if (topic_result != MPS_TOPIC_VALIDATE_OK) return false;

  //取得QoS、优先级和Retain属性，供后续发送调度使用。
  topic = mps_topic_find(topic_id);
  if (topic == NULL) return false;

  //新分配消息初始ref_count=1，该引用当前由本函数持有。
  if (!mps_message_pool_allocate(router->pool,&handle)) return false;

  //编码失败时消息尚未移交，必须释放原引用。
  if (!mps_frame_encode(router->pool,handle,topic_id,payload,payload_length))
  {
    mps_message_pool_release(router->pool,handle);
    return false;
  }

  //Retain成功后额外持有一个引用，后续发送引用释放时最新状态仍然有效。
  if (topic->retain && !mps_retain_set(&router->retain,router->pool,topic_id,handle))
  {
    mps_message_pool_release(router->pool,handle);
    return false;
  }

  //LED状态、温度替换同Topic的待发旧值；其他Topic保持原来的QoS入队策略。
  if (topic_id == 0x0002 || topic_id == 0x0003)
  {
    queued = enqueue_latest_state(router, topic_id, handle);
  }
  else
  {
    queued = mps_qos_queue_push(&router->tx_queue, topic->priority, handle);
  }

  //成功后原引用归队列；失败时调用者仍负责释放。
  if (!queued)
  {
    mps_message_pool_release(router->pool,handle);
    return false;
  }

  return true;
}

//新订阅端加入时复用Retain中的完整帧；成功后新增引用归发送队列。
bool mps_router_replay_retained(mps_router_t *router, uint16_t topic_id)
{
  const mps_topic_t *topic;   //提供方向、Retain属性和发送优先级
  mps_message_handle_t handle;//mps_retain_get为本次回放新增的引用
  bool queued;                //新增引用是否成功移交发送队列

  if (router == NULL || router->pool == NULL) return false;

  topic = mps_topic_find(topic_id);
  if (topic == NULL ||
      !topic->retain ||
      topic->direction != MPS_TOPIC_STM32_TO_LINUX)
  {
    return false;
  }

  //该Topic尚未发布过时没有最后状态，本轮无需回放。
  if (!mps_retain_get(&router->retain, router->pool, topic_id, &handle))
  {
    return true;
  }

  if (topic_id == 0x0002 || topic_id == 0x0003)
  {
    queued = enqueue_latest_state(router, topic_id, handle);
  }
  else
  {
    queued = mps_qos_queue_push(&router->tx_queue, topic->priority, handle);
  }

  if (!queued)
  {
    //回放引用没有成功移交，撤销mps_retain_get新增的使用权。
    mps_message_pool_release(router->pool, handle);
    return false;
  }

  return true;
}

//Transport按High、Medium、Low顺序取得下一条待发消息；成功后唯一引用移交给调用者。
bool mps_router_take_tx(mps_router_t *router, mps_message_handle_t *out_handle)
{
  if (router == NULL || router->pool == NULL || out_handle == NULL) return false;

  return mps_qos_queue_pop(&router->tx_queue,out_handle);
}
