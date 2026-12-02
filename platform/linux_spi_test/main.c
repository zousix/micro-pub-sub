#define _POSIX_C_SOURCE 200809L

#include "mps_crc16.h"
#include "mps_frame.h"
#include "mps_linux_gpio.h"
#include "mps_linux_spi.h"
#include "mps_linux_transport.h"

#include <errno.h>
#include <linux/spi/spidev.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define SPI_DEVICE "/dev/spidev2.0"
#define SPI_SPEED_HZ 100000
#define READY_GPIO 8
#define CLAIM_GPIO 9
#define GPIO_TIMEOUT_MS 100
#define EXPECTED_TOPIC_ID 0x0004
#define EXPECTED_FRAME_LENGTH 15
#define MAX_FRAME_LENGTH 267

//同时双向测试的Linux发送帧：control/led=1，完整帧长度12字节。
static const uint8_t linux_test_frame[] =
{
  0x4D, 0x50, 0x01, 0x01,
  0x00, 0x01, 0x00, 0x01,
  0x00, 0x01, 0xCD, 0x65
};

//最小业务帧：payload_length=0，完整帧长度11字节。
static const uint8_t linux_empty_payload_frame[] =
{
  0x4D, 0x50, 0x01, 0x01,
  0x00, 0x01, 0x00, 0x00,
  0x00, 0x89, 0x59
};

static uint8_t linux_max_frame[MAX_FRAME_LENGTH];

//构造最大267字节业务帧：Topic为ota/data，Payload为256字节。
static void build_linux_max_frame(void)
{
  uint16_t crc;
  uint16_t index;

  memset(linux_max_frame, 0, sizeof(linux_max_frame));
  linux_max_frame[0] = 0x4D;
  linux_max_frame[1] = 0x50;
  linux_max_frame[2] = 0x01;
  linux_max_frame[3] = 0x01;
  linux_max_frame[5] = 0x08;
  linux_max_frame[7] = 0x00;
  linux_max_frame[8] = 0x01;

  //ota/data元数据使用session_id=1、offset=0，随后填充248字节测试数据。
  linux_max_frame[9] = 0x01;
  for (index = 0; index < 248; index++)
  {
    linux_max_frame[17 + index] = (uint8_t)index;
  }

  crc = mps_crc16_ccitt_false(linux_max_frame, MAX_FRAME_LENGTH - 2);
  linux_max_frame[MAX_FRAME_LENGTH - 2] = (uint8_t)(crc & 0xFF);
  linux_max_frame[MAX_FRAME_LENGTH - 1] = (uint8_t)(crc >> 8);
}

//给STM32主循环留出观察CLAIM低电平并装载测试帧的时间。
static int wait_for_stm32_idle(void)
{
  struct timespec interval = {0, 5000000}; //约5毫秒

  while (nanosleep(&interval, &interval) < 0)
  {
    if (errno != EINTR) return -1;
  }

  return 0;
}

int main(void)
{
  mps_linux_spi_t spi = {.fd = -1};
  mps_linux_gpio_t gpio = {.ready_fd = -1, .claim_fd = -1};
  mps_linux_transport_t transport;
  mps_frame_view_t frame_view;
  mps_frame_decode_result_t decode_result;
  uint16_t rx_length;
  int exit_code = 1;

  build_linux_max_frame();

  if (mps_linux_gpio_open(&gpio, READY_GPIO, CLAIM_GPIO) < 0)
  {
    perror("open READY/CLAIM GPIO");
    goto cleanup;
  }

  if (mps_linux_spi_open(&spi, SPI_DEVICE, SPI_SPEED_HZ, SPI_MODE_0) < 0)
  {
    perror("open SPI");
    goto cleanup;
  }

  if (mps_linux_transport_init(&transport, &spi, &gpio, GPIO_TIMEOUT_MS) < 0)
  {
    perror("initialize Linux transport");
    goto cleanup;
  }

  if (mps_linux_transport_handshake(&transport) < 0)
  {
    perror("establish link session");
    goto cleanup;
  }

  printf("Handshake: session_id=%u\n", (unsigned int)transport.session_id);

  if (wait_for_stm32_idle() < 0)
  {
    perror("wait for STM32 idle");
    goto cleanup;
  }

  //不同长度交换：Linux发送12字节control/led，STM32返回15字节log/debug。
  if (mps_linux_transport_exchange(&transport,
                                   linux_test_frame,
                                   sizeof(linux_test_frame),
                                   false,
                                   &rx_length) < 0)
  {
    perror("exchange simultaneous payloads");
    goto cleanup;
  }

  if (rx_length != EXPECTED_FRAME_LENGTH)
  {
    fprintf(stderr, "unexpected STM32 frame length: %u\n", (unsigned int)rx_length);
    goto cleanup;
  }

  decode_result = mps_frame_decode_bytes(transport.payload_rx, rx_length, &frame_view);
  if (decode_result != MPS_FRAME_DECODE_OK)
  {
    fprintf(stderr, "decode STM32 frame failed: %d\n", (int)decode_result);
    goto cleanup;
  }

  if (frame_view.topic_id != EXPECTED_TOPIC_ID ||
      frame_view.payload_length != 4 ||
      memcmp(frame_view.payload, "TEST", 4) != 0)
  {
    fprintf(stderr,
            "unexpected STM32 frame: topic=%u payload_length=%u\n",
            (unsigned int)frame_view.topic_id,
            (unsigned int)frame_view.payload_length);
    goto cleanup;
  }

  printf("PASS different lengths: Linux->STM32=%u, STM32->Linux=%u, padding=3\n",
         (unsigned int)sizeof(linux_test_frame),
         (unsigned int)rx_length);

  if (wait_for_stm32_idle() < 0)
  {
    perror("wait before maximum frame");
    goto cleanup;
  }

  //最大帧交换：Linux发送267字节，STM32本次不发送业务帧。
  if (mps_linux_transport_exchange(&transport,
                                   linux_max_frame,
                                   sizeof(linux_max_frame),
                                   false,
                                   &rx_length) < 0)
  {
    perror("exchange maximum frame");
    goto cleanup;
  }

  if (rx_length != 0)
  {
    fprintf(stderr, "unexpected response during maximum frame: %u\n", (unsigned int)rx_length);
    goto cleanup;
  }

  printf("PASS maximum frame: Linux->STM32=%u\n", (unsigned int)sizeof(linux_max_frame));

  if (wait_for_stm32_idle() < 0)
  {
    perror("wait before empty-payload frame");
    goto cleanup;
  }

  //空Payload业务帧：链路执行11字节Payload阶段，业务Payload长度为0。
  if (mps_linux_transport_exchange(&transport,
                                   linux_empty_payload_frame,
                                   sizeof(linux_empty_payload_frame),
                                   false,
                                   &rx_length) < 0)
  {
    perror("exchange empty-payload frame");
    goto cleanup;
  }

  if (rx_length != 0)
  {
    fprintf(stderr, "unexpected response during empty-payload frame: %u\n", (unsigned int)rx_length);
    goto cleanup;
  }

  printf("PASS empty-payload frame: Linux->STM32=%u, payload length=0\n",
         (unsigned int)sizeof(linux_empty_payload_frame));

  if (wait_for_stm32_idle() < 0)
  {
    perror("wait before header-only transaction");
    goto cleanup;
  }

  //纯链路头事务：双方均不声明HAS_DATA，不执行Payload阶段。
  if (mps_linux_transport_exchange(&transport, NULL, 0, false, &rx_length) < 0)
  {
    perror("exchange header-only transaction");
    goto cleanup;
  }

  if (rx_length != 0)
  {
    fprintf(stderr, "unexpected frame during header-only transaction: %u\n", (unsigned int)rx_length);
    goto cleanup;
  }

  puts("PASS header-only transaction: no Payload stage");
  exit_code = 0;

cleanup:
  if (gpio.claim_fd >= 0) mps_linux_gpio_write_claim(&gpio, false);
  mps_linux_spi_close(&spi);
  mps_linux_gpio_close(&gpio);
  return exit_code;
}
