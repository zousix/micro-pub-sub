#define _POSIX_C_SOURCE 200809L

#include "mps_linux_app.h"
#include "mps_linux_router.h"
#include "mps_linux_spi_message.h"
#include "mps_linux_ota.h"
#include "mps_frame.h"

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

//阅读顺序：0.准备链路 → 1.Application发布 → 2.Router分发 → 3.SPI交换与接收。
//各线程实际由调度器并发执行，消息先后关系通过队列建立。
//main创建Application、Router和SPI三个线程，OTA等待仅在Application中消费业务队列。

//线程退出前已处理自己的消息引用；这里只记录非正常停止，资源统一由main清理。
static void *finish_worker(mps_linux_context_t *context)
{
  if (context != NULL && !atomic_load(&context->stopping))
  {
    atomic_store(&context->worker_failed, true);
  }

  return NULL;
}

//0. 在线程启动前，按SPI、GPIO、Transport顺序准备链路。
int mps_linux_context_open_link(mps_linux_context_t *context)
{
  int saved_errno; //失败清理前保存的原始错误原因

  if (context == NULL)
  {
    errno = EINVAL;
    return -1;
  }

  if (mps_linux_spi_open(&context->spi, "/dev/spidev2.0", 100000, 0) < 0)
  {
    return -1;
  }

  if (mps_linux_gpio_open(&context->gpio, 8, 9) < 0)
  {
    saved_errno = errno;
    mps_linux_gpio_close(&context->gpio);
    mps_linux_spi_close(&context->spi);
    errno = saved_errno;
    return -1;
  }

  uint32_t timeout_ms = context->ota_file_path != NULL ? 5000 : 100; //OTA期间等待STM32完成Flash准备。
  if (mps_linux_transport_init(&context->transport, &context->spi, &context->gpio, timeout_ms) < 0)
  {
    saved_errno = errno;
    mps_linux_gpio_close(&context->gpio);
    mps_linux_spi_close(&context->spi);
    errno = saved_errno;
    return -1;
  }

  return 0;
}

//1. Application入口：有OTA参数时发送固件，否则发布LED命令，随后保持接收和链路运行。
void *mps_linux_application_thread_main(void *argument)
{
  mps_linux_context_t *context = argument; //主程序传来的共享上下文地址
  mps_message_handle_t handle;             //Application申请的消息块引用
  uint8_t led_state = 1;                   //当前阶段请求打开LED
  mps_frame_view_t frame_view;             //收到消息的只读Payload视图
  mps_frame_decode_result_t decode_result; //接收业务帧的解码结果

  if (context == NULL) return finish_worker(context);

  if (context->ota_file_path != NULL)
  {
    FILE *firmware = fopen(context->ota_file_path, "rb");
    if (firmware == NULL)
    {
      perror("打开固件失败");
      atomic_store(&context->ota_done, true);
      return NULL;
    }

    bool sent = mps_linux_ota_send_file(context, firmware, context->ota_session_id, context->ota_image_version);
    int send_errno = errno; //关闭文件前保留发送失败的原因。
    if (fclose(firmware) != 0)
    {
      perror("关闭固件失败");
    }
    if (!sent)
    {
      errno = send_errno;
      perror("OTA发送失败");
      atomic_store(&context->ota_done, true);
      return NULL;
    }

    //Application可正常结束；main仍等SPI完成Success的ACK事务才关闭链路。
    printf("固件校验及启动记录保存成功\n");
    atomic_store(&context->ota_success, true);
    atomic_store(&context->ota_done, true);
    return NULL;
  }
  else
  {
    if (mps_linux_message_pool_allocate(&context->message_pool, &handle) < 0)
    {
      perror("message allocate");
      return finish_worker(context);
    }

    //编码器将led_state复制到消息块内，并保存完整帧长度。
    if (!mps_frame_encode(&context->message_pool.pool, handle, 0x0001, &led_state, 1))
    {
      fprintf(stderr, "control/led encode failed\n");
      (void)mps_linux_message_pool_release(&context->message_pool, handle);
      return finish_worker(context);
    }

    //本地发布队列满时保留命令引用，等待消费者腾出空位，不静默丢弃。
    while (mps_linux_queue_try_push(&context->publish_queue, handle) < 0)
    {
      if (errno != EAGAIN || atomic_load(&context->stopping))
      {
        if (errno != ECANCELED) perror("publish queue push");
        (void)mps_linux_message_pool_release(&context->message_pool, handle);
        return finish_worker(context);
      }

      struct timespec retry_interval = {0, 1000000}; //重试之间等待约1毫秒
      while (nanosleep(&retry_interval, &retry_interval) < 0)
      {
        if (errno != EINTR)
        {
          perror("publish queue retry sleep");
          (void)mps_linux_message_pool_release(&context->message_pool, handle);
          return finish_worker(context);
        }
      }
    }
  }

  //发送阶段结束后继续接收；入队成功的发送引用已归队列，不在此释放。
  while (!atomic_load(&context->stopping))
  {
    //出队成功后handle保存新的接收引用，不再是已移交的发布引用。
    if (mps_linux_queue_pop(&context->application_queue, &handle) < 0)
    {
      if (errno != ECANCELED) perror("Application queue pop");
      return finish_worker(context);
    }

    decode_result = mps_frame_decode(&context->message_pool.pool, handle, &frame_view);
    if (decode_result == MPS_FRAME_DECODE_OK)
    {
      if (frame_view.topic_id == 0x0002 && frame_view.payload_length == 1 && frame_view.payload[0] <= 1)
      {
        printf("LED实际状态：%s\n", frame_view.payload[0] ? "开启" : "关闭");
      }
      else if (frame_view.topic_id == 0x0003 && frame_view.payload_length == 4)
      {
        uint32_t value; //从小端Payload还原的32位值
        int64_t temperature; //有符号芯片温度，单位0.001℃

        value = (uint32_t)frame_view.payload[0]
              | ((uint32_t)frame_view.payload[1] << 8)
              | ((uint32_t)frame_view.payload[2] << 16)
              | ((uint32_t)frame_view.payload[3] << 24);

        temperature = value;
        if (value > INT32_MAX)
        {
          temperature -= 4294967296LL;
        }

        if (temperature >= -40000 && temperature <= 125000)
        {
          printf("芯片温度：%.3f ℃\n", (double)temperature / 1000.0);
        }
      }
      else if (frame_view.topic_id == 0x0004 &&
               frame_view.payload_length > 0 &&
               frame_view.payload_length <= 128)
      {
        //线路日志不含结尾字符，按Payload有效长度打印。
        printf("STM32日志：%.*s\n",
               (int)frame_view.payload_length,
               (const char *)frame_view.payload);
      }
    }

    //读取完成后结束接收引用，释放后不再访问frame_view.payload。
    (void)mps_linux_message_pool_release(&context->message_pool, handle);
  }
  return finish_worker(context);
}

//2. Router入口：轮流处理本地发布和STM32接收消息，再检查退出或休眠。
void *mps_linux_router_thread_main(void *argument)
{
  mps_linux_context_t *context = argument; //各线程共享的上下文地址
  mps_message_handle_t handle;             //本次出队取得的消息引用
  bool publish_stopped = false;           //发布队列已停止且排空
  bool receive_stopped = false;           //接收队列已停止且排空
  bool processed;                         //本轮是否取得过消息
  mps_message_handle_t pending_publish;    //发送队列满时由Router继续持有的原引用
  bool pending_publish_ready = false;     //本线程是否持有一条待发送入队消息

  if (context == NULL) return finish_worker(context);

  while (!atomic_load(&context->stopping))
  {
    processed = false;

    //优先重试上一条发布消息，队满时不取后续发布消息；反向接收仍继续处理。
    if (pending_publish_ready)
    {
      if (mps_linux_router_route_published(context, pending_publish))
      {
        pending_publish_ready = false;
        processed = true;
      }
    }
    else if (!publish_stopped)
    {
      if (mps_linux_queue_try_pop(&context->publish_queue, &handle) == 0)
      {
        processed = true;
        if (!mps_linux_router_route_published(context, handle))
        {
          pending_publish = handle;
          pending_publish_ready = true;
        }
      }
      else if (errno == ECANCELED)
      {
        publish_stopped = true;
      }
      else if (errno != EAGAIN)
      {
        perror("Router publish queue pop");
        goto release_pending;
      }
    }

    //SPI收到的STM32消息，校验后移交Application队列。
    if (!receive_stopped)
    {
      if (mps_linux_queue_try_pop(&context->router_rx_queue, &handle) == 0)
      {
        processed = true;
        mps_linux_router_route_received(context, handle);
      }
      else if (errno == ECANCELED)
      {
        receive_stopped = true;
      }
      else if (errno != EAGAIN)
      {
        perror("Router receive queue pop");
        goto release_pending;
      }
    }

    //两条输入队列均停止且排空后，Router才正常结束。
    if (publish_stopped && receive_stopped && !pending_publish_ready) break;

    if (!processed || pending_publish_ready)
    {
      struct timespec interval = {0, 1000000}; //无消息或发布拥塞时等待约1毫秒，仍处理反向接收
      while (nanosleep(&interval, &interval) < 0)
      {
        if (errno != EINTR)
        {
          perror("Router sleep");
          goto release_pending;
        }
      }
    }
  }

release_pending:
  //队列中的引用由main清理；只有这个未入队引用需要线程自己释放。
  if (pending_publish_ready)
  {
    (void)mps_linux_message_pool_release(&context->message_pool, pending_publish);
  }
  return finish_worker(context);
}

//3. SPI入口：握手 → 准备新帧 → 交换 → 释放发送引用 → 移交接收帧 → 提交ACK。
void *mps_linux_spi_thread_main(void *argument)
{
  mps_linux_context_t *context = argument; //主程序传来的共享上下文地址
  mps_message_handle_t handle;             //本轮出队取得的消息引用
  uint8_t *frame;                          //本轮提交的新帧地址，无新帧时为NULL
  uint16_t frame_length;                   //本轮提交的新帧长度，无新帧时为0
  bool reliable;                          //本轮新消息是否需要ACK和重传
  bool has_handle;                        //本轮是否持有需要释放的消息池引用
  uint16_t rx_length;                      //本次收到的STM32有效业务帧长度
  int result;                             //本次Transport事务结果
  int saved_errno;                        //释放引用前保存的事务错误原因
  uint32_t terminal_seq = 0;              //已提交接收的本次Success/Canceled，等下一事务送出ACK
  uint32_t terminal_session = 0;          //ACK必须来自相同链路会话

  if (context == NULL) return finish_worker(context);

  if (mps_linux_transport_handshake(&context->transport) < 0)
  {
    perror("Transport handshake");
    return finish_worker(context);
  }

  while (!atomic_load(&context->stopping))
  {
    //终态ACK完成后不再访问即将复位的STM32，等main结束所有线程。
    if (atomic_load(&context->ota_ack_sent))
    {
      struct timespec interval = {0, 1000000};
      (void)nanosleep(&interval, NULL);
      continue;
    }

    //每轮重新设置，不能沿用上一轮已释放的handle或帧地址。
    has_handle = false;
    frame = NULL;
    frame_length = 0;
    reliable = false;

    //旧Reliable帧等待ACK期间不取新消息，Transport继续使用内部副本。
    if (context->transport.payload_tx_length == 0 && context->transport.pending_tx_seq == 0)
    {
      result = mps_linux_qos_queue_try_pop(&context->spi_tx_queue, &handle);
      if (result == 0)
      {
        has_handle = true;
        if (!mps_linux_spi_prepare_tx_frame(context, handle, &frame, &frame_length, &reliable))
        {
          (void)mps_linux_message_pool_release(&context->message_pool, handle);
          continue;
        }
      }
      else if (errno != EAGAIN)
      {
        //停止且排空时正常退出，其他队列错误报告后退出。
        if (errno != ECANCELED) perror("SPI queue pop");
        return finish_worker(context);
      }
    }

    //没有新帧也执行交换，收取ACK、反向数据并推进内部旧帧重传。
    result = mps_linux_transport_exchange(&context->transport, frame, frame_length, reliable, &rx_length);
    saved_errno = errno;

    if (has_handle)
    {
      //Transport接受新帧时已保存副本；拒绝时报告失败并结束当前池引用。
      (void)mps_linux_message_pool_release(&context->message_pool, handle);
      has_handle = false;
    }

    if (result < 0)
    {
      errno = saved_errno;
      perror("Transport exchange");
      if (context->transport.payload_tx_length != 0)
      {
        fprintf(stderr, "Transport retains the frame; recovery is still required\n");
      }
      return finish_worker(context);
    }

    //只确认真正发出的链路头；收到Success的同一事务不能报告其ACK已经发出。
    if (terminal_seq != 0 && context->transport.session_id == terminal_session)
    {
      mps_link_header_t sent_header;
      if (mps_link_header_decode(context->transport.header_tx, &sent_header) == MPS_LINK_DECODE_OK &&
          sent_header.session_id == terminal_session && sent_header.ack_seq == terminal_seq)
      {
        atomic_store(&context->ota_ack_sent, true);
        terminal_seq = 0;
      }
    }

    if (rx_length > 0)
    {
      mps_frame_view_t terminal_view;
      bool terminal = false;
      if (context->ota_file_path != NULL && context->transport.received_frame_tx_seq != 0 &&
          mps_frame_decode_bytes(context->transport.payload_rx, rx_length, &terminal_view) == MPS_FRAME_DECODE_OK &&
          terminal_view.topic_id == 0x000A && terminal_view.payload_length == 12)
      {
        const uint8_t *p = terminal_view.payload;
        uint32_t id = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
        bool ending = atomic_load(&context->ota_end_requested);
        bool canceling = atomic_load(&context->ota_cancel_sent);
        if (id == context->ota_session_id && p[6] == 0 && p[7] == 0 && (ending || canceling))
        {
          uint32_t size = (uint32_t)p[8] | ((uint32_t)p[9] << 8) | ((uint32_t)p[10] << 16) | ((uint32_t)p[11] << 24);
          terminal = (ending && p[4] == 4 && p[5] == 100 && size == context->ota_image_size) ||
                     (canceling && p[4] == 6 && p[5] <= 100 && size <= context->ota_image_size);
        }
      }
      uint32_t received_seq = context->transport.received_frame_tx_seq;
      //移交完成前不开始新事务，确保payload_rx不会被覆盖。
      while (!mps_linux_spi_handoff_received_frame(context, rx_length))
      {
        if (atomic_load(&context->stopping)) return finish_worker(context);

        if (errno != EAGAIN && errno != ENOSPC)
        {
          if (errno != ECANCELED) perror("Router receive handoff");
          return finish_worker(context);
        }

        struct timespec retry_interval = {0, 1000000}; //池耗尽或队列满时约1毫秒后重试
        while (nanosleep(&retry_interval, &retry_interval) < 0)
        {
          if (errno != EINTR)
          {
            perror("Receive handoff sleep");
            return finish_worker(context);
          }
        }
      }

      //消息已进入Router队列，此时才允许后续链路头确认对端序号。
      if (!mps_linux_transport_commit_received_frame(&context->transport))
      {
        fprintf(stderr, "Transport receive commit failed\n");
        return finish_worker(context);
      }
      if (terminal)
      {
        terminal_seq = received_seq;
        terminal_session = context->transport.session_id;
      }
    }

    //成功事务之间稍作等待，避免无新消息时连续占用CPU和SPI总线。
    struct timespec interval = {0, 1000000}; //约1毫秒，不持有队列或消息池锁
    while (nanosleep(&interval, &interval) < 0)
    {
      if (errno != EINTR)
      {
        perror("SPI loop sleep");
        return finish_worker(context);
      }
    }
  }
  return finish_worker(context);
}
