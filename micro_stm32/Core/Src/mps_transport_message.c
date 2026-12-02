#include "mps_transport_message.h"
#include "mps_topic.h"
#include "mps_ota_flash.h"

#include <stddef.h>
#include <string.h>

//复制待提交接收帧到消息池；成功移交Router后才提交接收ACK。
void mps_transport_handoff_received(mps_transport_t *transport, mps_router_t *router)
{
  mps_message_handle_t handle;
  uint8_t *frame;
  uint16_t frame_length;

  if (transport == NULL || router == NULL || router->pool == NULL) return;

  if (!transport->received_frame_ready) return;

  frame_length = transport->rx_header.valid_length;

  if (!mps_message_pool_allocate(router->pool,&handle)) return;

  frame = mps_message_pool_get_frame(router->pool,handle);
  if (frame == NULL)
  {
    mps_message_pool_release(router->pool,handle);
    return;
  }

  memcpy(frame,transport->payload_rx,frame_length);

  if (!mps_message_pool_set_frame_length(router->pool,handle,frame_length))
  {
    mps_message_pool_release(router->pool,handle);
    return;
  }

  if (!mps_router_enqueue_received(router,handle))
  {
    mps_message_pool_release(router->pool,handle);
    return;
  }

  mps_transport_commit_received_frame(transport);
}

//从QoS队列取得完整帧；Transport接受副本后释放消息池发送引用。
void mps_transport_handoff_tx(mps_transport_t *transport, mps_router_t *router, const mps_ota_context_t *ota)
{
  mps_message_handle_t handle;
  mps_frame_view_t frame_view;
  mps_frame_decode_result_t decode_result;
  const mps_topic_t *topic;
  bool reliable;
  uint8_t *frame;
  uint16_t frame_length;

  if (transport == NULL || router == NULL || router->pool == NULL) return;

  //标记只绑定当前一条Success；现有ACK处理会在确认它后清空发送缓冲和待确认序号。
  if (transport->reboot_after_ack)
  {
    if (transport->pending_tx_seq == 0 && transport->payload_tx_length == 0 &&
        transport->state == MPS_TRANSPORT_IDLE &&
        HAL_GPIO_ReadPin(transport->claim_port, transport->claim_pin) == GPIO_PIN_RESET)
    {
      mps_ota_flash_reboot();
    }
    return;
  }

  if (transport->session_id == 0) return;
  if (transport->state != MPS_TRANSPORT_IDLE) return;
  if (transport->payload_tx_length != 0) return;
  if (transport->pending_tx_seq != 0) return;

  if (!mps_router_take_tx(router,&handle)) return;

  frame = mps_message_pool_get_frame(router->pool,handle);
  if (frame == NULL)
  {
    mps_message_pool_release(router->pool,handle);
    return;
  }

  if (!mps_message_pool_get_frame_length(router->pool,handle,&frame_length))
  {
    mps_message_pool_release(router->pool,handle);
    return;
  }

  decode_result = mps_frame_decode(router->pool,handle,&frame_view);
  if (decode_result != MPS_FRAME_DECODE_OK)
  {
    mps_message_pool_release(router->pool,handle);
    return;
  }

  topic = mps_topic_find(frame_view.topic_id);
  if (topic == NULL)
  {
    mps_message_pool_release(router->pool,handle);
    return;
  }

  reliable = topic->qos == MPS_TOPIC_RELIABLE;

  if (!mps_transport_set_tx_frame(transport,frame,frame_length,reliable))
  {
    if (!mps_qos_queue_push(&router->tx_queue,topic->priority,handle))
    {
      mps_message_pool_release(router->pool,handle);
    }
    return;
  }

  //装载成功后才识别Success，不能将仅仅入队当成已经收到ACK。
  if (ota != NULL && ota->reboot_pending && reliable &&
      frame_view.topic_id == 0x000A && frame_view.payload_length == 12 &&
      frame_view.payload[4] == 4 && frame_view.payload[5] == 100 &&
      frame_view.payload[6] == 0 && frame_view.payload[7] == 0)
  {
    uint32_t session_id = (uint32_t)frame_view.payload[0]
                        | ((uint32_t)frame_view.payload[1] << 8)
                        | ((uint32_t)frame_view.payload[2] << 16)
                        | ((uint32_t)frame_view.payload[3] << 24);
    if (session_id == ota->start.session_id)
    {
      transport->reboot_after_ack = true;
    }
  }

  mps_message_pool_release(router->pool,handle);
}
