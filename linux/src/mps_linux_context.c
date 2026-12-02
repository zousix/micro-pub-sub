#include "mps_linux_context.h"

#include <errno.h>
#include <stddef.h>

//按消息池、发布队列、接收队列、业务队列、QoS发送队列顺序初始化。
int mps_linux_context_init_resources(mps_linux_context_t *context)
{
  int saved_errno; //回滚资源前保存的原始初始化错误

  if (context == NULL)
  {
    errno = EINVAL;
    return -1;
  }

  atomic_init(&context->stopping, false);
  atomic_init(&context->worker_failed, false);
  atomic_init(&context->ota_success, false);
  atomic_init(&context->ota_ack_sent, false);
  atomic_init(&context->ota_done, false);
  atomic_init(&context->ota_cancel_requested, false);
  atomic_init(&context->ota_end_requested, false);
  atomic_init(&context->ota_cancel_sent, false);
  context->ota_start_sent = false;
  context->ota_image_size = 0;

  if (mps_linux_message_pool_init(&context->message_pool) < 0) return -1;

  if (mps_linux_queue_init(&context->publish_queue) < 0)
  {
    saved_errno = errno;
    goto destroy_message_pool;
  }

  if (mps_linux_queue_init(&context->router_rx_queue) < 0)
  {
    saved_errno = errno;
    goto destroy_publish_queue;
  }

  if (mps_linux_queue_init(&context->application_queue) < 0)
  {
    saved_errno = errno;
    goto destroy_router_rx_queue;
  }

  if (mps_linux_qos_queue_init(&context->spi_tx_queue) < 0)
  {
    saved_errno = errno;
    goto destroy_application_queue;
  }

  return 0;

destroy_application_queue:
  mps_linux_queue_destroy(&context->application_queue);
destroy_router_rx_queue:
  mps_linux_queue_destroy(&context->router_rx_queue);
destroy_publish_queue:
  mps_linux_queue_destroy(&context->publish_queue);
destroy_message_pool:
  mps_linux_message_pool_destroy(&context->message_pool);
  errno = saved_errno;
  return -1;
}
