#define _POSIX_C_SOURCE 200809L

#include "mps_linux_transport.h"
#include "mps_frame.h"
#include "mps_sequence.h"

#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

//绑定SPI和GPIO，初始化链路上下文。
int mps_linux_transport_init(mps_linux_transport_t *transport, mps_linux_spi_t *spi, mps_linux_gpio_t *gpio, uint32_t timeout_ms)
{
  if (transport == NULL || spi == NULL || gpio == NULL || timeout_ms == 0)
  {
    errno = EINVAL;
    return -1;
  }

  if (spi->fd < 0 || gpio->ready_fd < 0 || gpio->claim_fd < 0)
  {
    errno = EBADF;
    return -1;
  }

  //会话编号和收发缓冲区清零，等待后续建立会话。
  memset(transport, 0, sizeof(*transport));
  transport->spi = spi;
  transport->gpio = gpio;
  transport->timeout_ms = timeout_ms;

  return 0;
}

//等待指定毫秒数；被信号打断时只重试剩余时间。
static int sleep_ms(uint32_t milliseconds)
{
  struct timespec interval;

  interval.tv_sec = milliseconds / 1000;
  interval.tv_nsec = (long)(milliseconds % 1000) * 1000000L;
  while (nanosleep(&interval, &interval) < 0)
  {
    if (errno != EINTR) return -1;
  }
  return 0;
}

//读取Linux单调时钟并转换为毫秒。
static int monotonic_ms(uint64_t *out_ms)
{
  struct timespec now;

  if (out_ms == NULL)
  {
    errno = EINVAL;
    return -1;
  }

  if (clock_gettime(CLOCK_MONOTONIC, &now) < 0) return -1;

  *out_ms =
      (uint64_t)now.tv_sec * 1000 +
      (uint64_t)now.tv_nsec / 1000000;
  return 0;
}

//正式构建接受所有匹配ACK；故障注入构建在首次重传前故意忽略ACK。
static bool accept_received_ack(const mps_linux_transport_t *transport)
{
#if defined(MPS_TEST_SUPPRESS_ALL_ACKS)
  (void)transport;
  return false;
#elif defined(MPS_TEST_SUPPRESS_ACK_UNTIL_RETRY)
  return transport->retry_count != 0;
#else
  (void)transport;
  return true;
#endif
}

#if defined(MPS_TEST_SUPPRESS_OUTGOING_ACK_UNTIL_RETRANSMIT)
static bool test_outgoing_ack_enabled;
#endif

//正式构建始终发送最近确认；故障注入构建可暂时压制发往STM32的ACK。
static uint32_t outgoing_ack_seq(const mps_linux_transport_t *transport)
{
#if defined(MPS_TEST_SUPPRESS_ALL_OUTGOING_ACKS)
  (void)transport;
  return 0;
#elif defined(MPS_TEST_SUPPRESS_OUTGOING_ACK_UNTIL_RETRANSMIT)
  return test_outgoing_ack_enabled ? transport->last_rx_seq : 0;
#else
  return transport->last_rx_seq;
#endif
}

//开始新链路会话时清除旧会话的序号、待确认帧和重试状态。
static void reset_link_session(mps_linux_transport_t *transport)
{
  if ((transport->pending_tx_seq != 0) && (transport->uncertain_tx_seq == 0))
  {
    transport->uncertain_tx_seq = transport->pending_tx_seq;
  }

  transport->session_id = 0;
  transport->last_tx_seq = 0;
  transport->pending_tx_seq = 0;
  transport->last_rx_seq = 0;
  transport->received_frame_ready = false;
  transport->received_frame_tx_seq = 0;
  transport->tx_needs_send = false;
  transport->ack_wait_start_ms = 0;
  transport->retry_due_ms = 0;
  transport->retry_count = 0;
  transport->retry_backoff = false;
  transport->retransmit = false;
  transport->retry_exhausted = false;
  transport->payload_tx_length = 0;
}

bool mps_linux_transport_take_uncertain_tx(mps_linux_transport_t *transport, uint32_t *out_tx_seq)
{
  if (transport == NULL || out_tx_seq == NULL || transport->uncertain_tx_seq == 0) return false;

  *out_tx_seq = transport->uncertain_tx_seq;
  transport->uncertain_tx_seq = 0;
  return true;
}

//接收帧成功移交上层后，才将其Reliable序号用于后续链路头ACK。
bool mps_linux_transport_commit_received_frame(mps_linux_transport_t *transport)
{
  if (transport == NULL || !transport->received_frame_ready) return false;

  if (transport->received_frame_tx_seq != 0)
  {
    transport->last_rx_seq = transport->received_frame_tx_seq;
  }

  transport->received_frame_ready = false;
  transport->received_frame_tx_seq = 0;
  return true;
}

#if defined(MPS_TEST_CORRUPT_FIRST_HEADER)
static bool test_header_corrupted;
#endif

#if defined(MPS_TEST_CORRUPT_FIRST_PAYLOAD)
static bool test_payload_corrupted;
#endif

//生成非零的随机会话编号，成功后才写入输出参数。
static int make_session_id(uint32_t *session_id)
{
  int fd;
  uint32_t number;
  ssize_t length;

  if (session_id == NULL)
  {
    errno = EINVAL;
    return -1;
  }

  fd = open("/dev/urandom", O_RDONLY);
  if (fd < 0) return -1;

  while (true)
  {
    length = read(fd, &number, sizeof(number));
    if (length < 0 && errno == EINTR) continue;

    if (length != sizeof(number))
    {
      int saved_errno = length < 0 ? errno : EIO;
      close(fd);
      errno = saved_errno;
      return -1;
    }

    //0保留为未建立会话，读到0时重新生成。
    if (number != 0) break;
  }

  if (close(fd) < 0) return -1;
  *session_id = number;
  return 0;
}

//完成STM32无会话时的两轮启动握手，并确认会话编号回显。
int mps_linux_transport_handshake(mps_linux_transport_t *transport)
{
  uint32_t session_id;
  mps_link_header_t tx_header = {0};
  mps_link_header_t rx_header;
  int result;

  if (transport == NULL || transport->spi == NULL || transport->gpio == NULL || transport->timeout_ms == 0)
  {
    errno = EINVAL;
    return -1;
  }

  if (transport->spi->fd < 0 || transport->gpio->ready_fd < 0 || transport->gpio->claim_fd < 0)
  {
    errno = EBADF;
    return -1;
  }

  reset_link_session(transport);
  if (make_session_id(&session_id) < 0) return -1;

  tx_header.flags = MPS_LINK_FLAG_SESSION_RESET;
  tx_header.session_id = session_id;
  if (mps_link_header_encode(&tx_header, transport->header_tx) == false)
  {
    errno = EINVAL;
    return -1;
  }

  //上一个进程可能在CLAIM=1时异常退出，sysfs输出会保留高电平，使STM32停在
  //RECOVERY里等待CLAIM释放。先拉低CLAIM并留出观察时间，让STM32回到IDLE，
  //再声明新会话，避免崩溃后永久占用链路。
  if (mps_linux_gpio_write_claim(transport->gpio, false) < 0) return -1;
  if (sleep_ms(10) < 0) return -1;

  //Linux主动声明新会话；STM32无会话和保留旧会话两种状态都能响应。
  if (mps_linux_gpio_write_claim(transport->gpio, true) < 0) return -1;
  if (mps_linux_gpio_wait_ready(transport->gpio, true, transport->timeout_ms) < 0)
  {
    int saved_errno = errno;
    mps_linux_gpio_write_claim(transport->gpio, false);
    errno = saved_errno;
    return -1;
  }

  //本阶段开始前清除旧下降沿通知，此后由SPI线程独占该READY描述符。
  if (mps_linux_gpio_prepare_ready_fall(transport->gpio) < 0)
  {
    int saved_errno = errno;
    mps_linux_gpio_write_claim(transport->gpio, false);
    errno = saved_errno;
    return -1;
  }

  result = mps_linux_spi_transfer(transport->spi, transport->header_tx, transport->header_rx, MPS_LINK_HEADER_SIZE);
  if (result < 0)
  {
    int saved_errno = errno;
    mps_linux_gpio_write_claim(transport->gpio, false);
    errno = saved_errno;
    return -1;
  }

  //等STM32结束当前阶段，再释放本次事务。
  result = mps_linux_gpio_wait_ready_fall(transport->gpio, transport->timeout_ms);
  if (result < 0)
  {
    int saved_errno = errno;
    mps_linux_gpio_write_claim(transport->gpio, false);
    errno = saved_errno;
    return -1;
  }

  if (mps_linux_gpio_write_claim(transport->gpio, false) < 0) return -1;

  //先校验收到的链路头，再确认它属于会话握手。
  if (mps_link_header_decode(transport->header_rx, &rx_header) != MPS_LINK_DECODE_OK)
  {
    errno = EBADMSG;
    return -1;
  }

  //对端回显相同编号后，才保存为已建立的会话。
  if ((rx_header.flags == MPS_LINK_FLAG_SESSION_RESET) &&
      (rx_header.session_id == session_id))
  {
    transport->session_id = session_id;
    //握手完成后保持CLAIM低电平，让STM32任务完成事务收尾。
    return sleep_ms(MPS_LINUX_CLAIM_RELEASE_MS);
  }

  //首次响应可能是STM32旧会话头或session_id=0的重置头；第二轮确认新编号。
  //两轮握手之间同样保留低电平，避免轮询任务漏掉事务边界。
  if (sleep_ms(MPS_LINUX_CLAIM_RELEASE_MS) < 0) return -1;

  //第二轮复用相同链路头，等待STM32准备好会话编号回显。
  if (mps_linux_gpio_write_claim(transport->gpio, true) < 0) return -1;
  if (mps_linux_gpio_wait_ready(transport->gpio, true, transport->timeout_ms) < 0)
  {
    int saved_errno = errno;
    mps_linux_gpio_write_claim(transport->gpio, false);
    errno = saved_errno;
    return -1;
  }

  //本阶段开始前清除旧下降沿通知，此后由SPI线程独占该READY描述符。
  if (mps_linux_gpio_prepare_ready_fall(transport->gpio) < 0)
  {
    int saved_errno = errno;
    mps_linux_gpio_write_claim(transport->gpio, false);
    errno = saved_errno;
    return -1;
  }

  result = mps_linux_spi_transfer(transport->spi, transport->header_tx, transport->header_rx, MPS_LINK_HEADER_SIZE);
  if (result < 0)
  {
    int saved_errno = errno;
    mps_linux_gpio_write_claim(transport->gpio, false);
    errno = saved_errno;
    return -1;
  }

  result = mps_linux_gpio_wait_ready_fall(transport->gpio, transport->timeout_ms);
  if (result < 0)
  {
    int saved_errno = errno;
    mps_linux_gpio_write_claim(transport->gpio, false);
    errno = saved_errno;
    return -1;
  }

  if (mps_linux_gpio_write_claim(transport->gpio, false) < 0) return -1;

  if (mps_link_header_decode(transport->header_rx, &rx_header) != MPS_LINK_DECODE_OK)
  {
    errno = EBADMSG;
    return -1;
  }

  if (rx_header.flags != MPS_LINK_FLAG_SESSION_RESET || rx_header.session_id != session_id)
  {
    errno = EPROTO;
    return -1;
  }

  transport->session_id = session_id;
  //握手完成后保持CLAIM低电平，让STM32任务完成事务收尾。
  return sleep_ms(MPS_LINUX_CLAIM_RELEASE_MS);
}

//在已建立的会话中交换链路头和业务帧。
int mps_linux_transport_exchange(mps_linux_transport_t *transport, const uint8_t *tx_frame, uint16_t tx_length, bool reliable, uint16_t *rx_length)
{
  mps_link_header_t tx_header = {0};
  mps_link_header_t rx_header;
  mps_frame_decode_result_t decode_result;
  mps_frame_view_t frame_view;
  mps_seq_result_t seq_result;
  uint64_t current_ms;
  uint16_t clock_length; //业务帧阶段实际交换的字节数
  int result;
#if defined(MPS_TEST_CORRUPT_FIRST_HEADER)
  bool corrupt_header_this_exchange = false;
#endif
#if defined(MPS_TEST_CORRUPT_FIRST_PAYLOAD)
  bool corrupt_payload_this_exchange = false;
#endif

  if (rx_length == NULL)
  {
    errno = EINVAL;
    return -1;
  }

  *rx_length = 0;

  if (transport == NULL || transport->spi == NULL || transport->gpio == NULL)
  {
    errno = EINVAL;
    return -1;
  }

  if (transport->session_id == 0)
  {
    errno = ENOTCONN;
    return -1;
  }

  //待提交新帧占用payload_rx，拒绝新事务以防覆盖；调用者先完成移交。
  if (transport->received_frame_ready)
  {
    errno = EBUSY;
    return -1;
  }

  if (transport->retry_exhausted)
  {
    errno = ETIMEDOUT;
    return -1;
  }

  //退避到期后，本次exchange主动发起相同序号和相同业务帧的重传。
  if (transport->retry_backoff)
  {
    if (monotonic_ms(&current_ms) < 0) return -1;

    if (current_ms >= transport->retry_due_ms)
    {
      transport->retry_backoff = false;
      transport->retransmit = true;
      transport->tx_needs_send = true;
    }
  }

  if (tx_length > MPS_LINK_MAX_WIRE_SIZE || (tx_length > 0 && tx_frame == NULL))
  {
    errno = EINVAL;
    return -1;
  }

  //调用者提供新帧时，将它转换为Linux Transport内部发送状态。
  if (tx_length > 0)
  {
    if (transport->payload_tx_length != 0 || transport->pending_tx_seq != 0)
    {
      errno = EBUSY;
      return -1;
    }

    memmove(transport->payload_tx, tx_frame, tx_length);

    if (reliable)
    {
      transport->last_tx_seq = mps_seq_next(transport->last_tx_seq);
      transport->pending_tx_seq = transport->last_tx_seq;
      transport->ack_wait_start_ms = 0;
      transport->retry_due_ms = 0;
      transport->retry_count = 0;
      transport->retry_backoff = false;
      transport->retransmit = false;
      transport->retry_exhausted = false;
    }
    else
    {
      transport->pending_tx_seq = 0;
    }

    transport->tx_needs_send = true;
    transport->payload_tx_length = tx_length;
  }

  //普通链路头始终携带最近接收确认；只有待发送帧才声明HAS_DATA。
  tx_header.session_id = transport->session_id;
  tx_header.ack_seq = outgoing_ack_seq(transport);
  if (transport->tx_needs_send && transport->payload_tx_length > 0)
  {
    tx_header.flags = MPS_LINK_FLAG_HAS_DATA;
    if (transport->retransmit)
    {
      tx_header.flags |= MPS_LINK_FLAG_RETRANSMIT;
    }
    tx_header.valid_length = transport->payload_tx_length;
    tx_header.wire_length = transport->payload_tx_length;
    tx_header.tx_seq = transport->pending_tx_seq;
  }

  //将链路说明编码到24字节发送缓冲区。
  if (mps_link_header_encode(&tx_header, transport->header_tx) == false)
  {
    errno = EINVAL;
    return -1;
  }

#if defined(MPS_TEST_CORRUPT_FIRST_HEADER)
  if (!test_header_corrupted)
  {
    transport->header_tx[22] ^= 0x01;
    test_header_corrupted = true;
    corrupt_header_this_exchange = true;
  }
#endif

  //正常事务由Linux先声明CLAIM，再等STM32准备链路头DMA。
  if (mps_linux_gpio_write_claim(transport->gpio, true) < 0) return -1;

  if (mps_linux_gpio_wait_ready(transport->gpio, true, transport->timeout_ms) < 0)
  {
    int saved_errno = errno;
    mps_linux_gpio_write_claim(transport->gpio, false);
    errno = saved_errno;
    return -1;
  }

  //本阶段开始前清除旧下降沿通知，此后由SPI线程独占该READY描述符。
  if (mps_linux_gpio_prepare_ready_fall(transport->gpio) < 0)
  {
    int saved_errno = errno;
    mps_linux_gpio_write_claim(transport->gpio, false);
    errno = saved_errno;
    return -1;
  }

  result = mps_linux_spi_transfer(transport->spi, transport->header_tx, transport->header_rx, MPS_LINK_HEADER_SIZE);
#if defined(MPS_TEST_CORRUPT_FIRST_HEADER)
  if (corrupt_header_this_exchange)
  {
    transport->header_tx[22] ^= 0x01;
  }
#endif
  if (result < 0)
  {
    int saved_errno = errno;
    mps_linux_gpio_write_claim(transport->gpio, false);
    errno = saved_errno;
    return -1;
  }

  //解码STM32链路头，取得对端的会话、标志和长度。
  if (mps_link_header_decode(transport->header_rx, &rx_header) != MPS_LINK_DECODE_OK)
  {
    mps_linux_gpio_write_claim(transport->gpio, false);
    errno = EBADMSG;
    return -1;
  }

  //当前接受STM32空链路头或带有反向业务帧的链路头。
  if ((rx_header.session_id != transport->session_id) ||
      ((rx_header.flags != 0) &&
       (rx_header.flags != MPS_LINK_FLAG_HAS_DATA) &&
       (rx_header.flags !=
        (MPS_LINK_FLAG_HAS_DATA | MPS_LINK_FLAG_RETRANSMIT))))
  {
    mps_linux_gpio_write_claim(transport->gpio, false);
    errno = EPROTO;
    return -1;
  }

  if (accept_received_ack(transport) &&
      (transport->tx_needs_send == false) &&
      mps_seq_ack_matches(transport->pending_tx_seq, rx_header.ack_seq))
  {
    transport->pending_tx_seq = 0;
    transport->payload_tx_length = 0;
    transport->ack_wait_start_ms = 0;
    transport->retry_due_ms = 0;
    transport->retry_count = 0;
    transport->retry_backoff = false;
    transport->retransmit = false;
    transport->retry_exhausted = false;
  }

  //优先处理本次收到的ACK；仍未确认时才计算超时、退避和重试耗尽。
  if ((transport->pending_tx_seq != 0) &&
      (transport->tx_needs_send == false) &&
      (transport->retry_backoff == false) &&
      (transport->retry_exhausted == false))
  {
    if (monotonic_ms(&current_ms) < 0)
    {
      mps_linux_gpio_write_claim(transport->gpio, false);
      return -1;
    }

    if ((current_ms - transport->ack_wait_start_ms) >= MPS_LINUX_ACK_TIMEOUT_MS)
    {
      if (transport->retry_count >= MPS_LINUX_MAX_RETRIES)
      {
        transport->retry_exhausted = true;
      }
      else
      {
        transport->retry_due_ms =
            current_ms +
            (MPS_LINUX_RETRY_BACKOFF_BASE_MS << transport->retry_count);
        transport->retry_count++;
        transport->retry_backoff = true;
      }
    }
  }

  //SPI全双工交换使用双方线路长度的较大值。
  clock_length = tx_header.wire_length;
  if (rx_header.wire_length > clock_length)
  {
    clock_length = rx_header.wire_length;
  }

  //实际交换长度不能超过本地收发缓冲区容量。
  if (clock_length > sizeof(transport->payload_rx))
  {
    mps_linux_gpio_write_claim(transport->gpio, false);
    errno = EMSGSIZE;
    return -1;
  }

  //等待链路头完成的下降沿；即使READY已为下一阶段再次拉高，通知仍然有效。
  if (mps_linux_gpio_wait_ready_fall(transport->gpio, transport->timeout_ms) < 0)
  {
    int saved_errno = errno;
    mps_linux_gpio_write_claim(transport->gpio, false);
    errno = saved_errno;
    return -1;
  }

  if (clock_length > 0)
  {
    //业务帧DMA准备好后才开始第二次SPI交换，期间保持CLAIM为高。
    if (mps_linux_gpio_wait_ready(transport->gpio, true, transport->timeout_ms) < 0)
    {
      int saved_errno = errno;
      mps_linux_gpio_write_claim(transport->gpio, false);
      errno = saved_errno;
      return -1;
    }

    if (transport->tx_needs_send && clock_length > transport->payload_tx_length)
    {
      memset(&transport->payload_tx[transport->payload_tx_length],
             0,
             clock_length - transport->payload_tx_length);
    }

#if defined(MPS_TEST_CORRUPT_FIRST_PAYLOAD)
    if (!test_payload_corrupted &&
        transport->tx_needs_send &&
        transport->payload_tx_length > 9)
    {
      transport->payload_tx[9] ^= 0x01;
      test_payload_corrupted = true;
      corrupt_payload_this_exchange = true;
    }
#endif

    //清除链路头阶段遗留通知，再监听这次Payload完成的下降沿。
    if (mps_linux_gpio_prepare_ready_fall(transport->gpio) < 0)
    {
      int saved_errno = errno;
      mps_linux_gpio_write_claim(transport->gpio, false);
      errno = saved_errno;
      return -1;
    }

    result = mps_linux_spi_transfer(
        transport->spi,
        transport->tx_needs_send ? transport->payload_tx : transport->payload_padding,
        transport->payload_rx,
        clock_length);
#if defined(MPS_TEST_CORRUPT_FIRST_PAYLOAD)
    if (corrupt_payload_this_exchange)
    {
      transport->payload_tx[9] ^= 0x01;
    }
#endif
    if (result < 0)
    {
      int saved_errno = errno;
      mps_linux_gpio_write_claim(transport->gpio, false);
      errno = saved_errno;
      return -1;
    }

    if (mps_linux_gpio_wait_ready_fall(transport->gpio, transport->timeout_ms) < 0)
    {
      int saved_errno = errno;
      //ioctl已经成功，Payload可能已到达对端；下次发送相同序号时必须标记重传。
      if (transport->pending_tx_seq != 0) transport->retransmit = true;
      mps_linux_gpio_write_claim(transport->gpio, false);
      errno = saved_errno;
      return -1;
    }

    if (transport->tx_needs_send)
    {
      if ((transport->pending_tx_seq != 0) &&
          (monotonic_ms(&transport->ack_wait_start_ms) < 0))
      {
        int saved_errno = errno;
        mps_linux_gpio_write_claim(transport->gpio, false);
        errno = saved_errno;
        return -1;
      }

      transport->tx_needs_send = false;
      transport->retransmit = false;
      if (transport->pending_tx_seq == 0)
      {
        transport->payload_tx_length = 0;
      }
    }
  }

  if (mps_linux_gpio_write_claim(transport->gpio, false) < 0) return -1;

  if ((rx_header.flags & MPS_LINK_FLAG_HAS_DATA) != 0)
  {
    decode_result = mps_frame_decode_bytes(transport->payload_rx, rx_header.valid_length, &frame_view);
    if (decode_result != MPS_FRAME_DECODE_OK)
    {
      errno = EBADMSG;
      return -1;
    }

    if (rx_header.tx_seq != 0)
    {
      seq_result = mps_seq_classify(transport->last_rx_seq, rx_header.tx_seq);
      if (seq_result == MPS_SEQ_BAD)
      {
        errno = EPROTO;
        return -1;
      }

      if (seq_result == MPS_SEQ_NEW)
      {
        transport->received_frame_ready = true;
        transport->received_frame_tx_seq = rx_header.tx_seq;
        *rx_length = rx_header.valid_length;
      }

#if defined(MPS_TEST_SUPPRESS_OUTGOING_ACK_UNTIL_RETRANSMIT)
      if ((rx_header.flags & MPS_LINK_FLAG_RETRANSMIT) != 0)
      {
        test_outgoing_ack_enabled = true;
      }
#endif
    }
    else
    {
      transport->received_frame_ready = true;
      transport->received_frame_tx_seq = 0;
      *rx_length = rx_header.valid_length;
    }
  }

  if (transport->retry_exhausted)
  {
    errno = ETIMEDOUT;
    return -1;
  }

  //事务已经释放CLAIM；保持低电平，供STM32的1ms轮询任务观察并回到IDLE。
  return sleep_ms(MPS_LINUX_CLAIM_RELEASE_MS);
}
