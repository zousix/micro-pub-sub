#define _POSIX_C_SOURCE 200809L

#include "mps_linux_gpio.h"
#include "mps_linux_spi.h"
#include "mps_linux_transport.h"

#include <errno.h>
#include <linux/spi/spidev.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#define SPI_DEVICE "/dev/spidev2.0"
#define SPI_SPEED_HZ 100000
#define READY_GPIO 8
#define CLAIM_GPIO 9
#define GPIO_TIMEOUT_MS 100

//Reliable测试帧：control/led=1，完整帧长度12字节。
static const uint8_t reliable_test_frame[] =
{
  0x4D, 0x50, 0x01, 0x01,
  0x00, 0x01, 0x00, 0x01,
  0x00, 0x01, 0xCD, 0x65
};

//给STM32主循环留出观察CLAIM低电平并推进到IDLE的时间。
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
  uint16_t rx_length;
  int exit_code = 1;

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
    perror("wait before Reliable send");
    goto cleanup;
  }

  if (mps_linux_transport_exchange(&transport,
                                   reliable_test_frame,
                                   sizeof(reliable_test_frame),
                                   true,
                                   &rx_length) < 0)
  {
    perror("send Reliable frame");
    goto cleanup;
  }

  if (transport.pending_tx_seq != 1 ||
      transport.tx_needs_send ||
      transport.payload_tx_length != sizeof(reliable_test_frame) ||
      transport.retry_count != 0)
  {
    fprintf(stderr,
            "invalid pending state: seq=%u needs_send=%u length=%u retries=%u\n",
            (unsigned int)transport.pending_tx_seq,
            transport.tx_needs_send ? 1U : 0U,
            (unsigned int)transport.payload_tx_length,
            (unsigned int)transport.retry_count);
    goto cleanup;
  }

  if (wait_for_stm32_idle() < 0)
  {
    perror("wait before ACK poll");
    goto cleanup;
  }

  if (mps_linux_transport_exchange(&transport, NULL, 0, false, &rx_length) < 0)
  {
    perror("poll Reliable ACK");
    goto cleanup;
  }

  if (transport.pending_tx_seq != 0 ||
      transport.payload_tx_length != 0 ||
      transport.retry_count != 0 ||
      transport.retry_backoff ||
      transport.retransmit ||
      transport.retry_exhausted)
  {
    fprintf(stderr,
            "ACK cleanup failed: seq=%u length=%u retries=%u backoff=%u retransmit=%u exhausted=%u\n",
            (unsigned int)transport.pending_tx_seq,
            (unsigned int)transport.payload_tx_length,
            (unsigned int)transport.retry_count,
            transport.retry_backoff ? 1U : 0U,
            transport.retransmit ? 1U : 0U,
            transport.retry_exhausted ? 1U : 0U);
    goto cleanup;
  }

  puts("PASS Reliable Linux->STM32: tx_seq=1 ack_seq=1");
  exit_code = 0;

cleanup:
  if (gpio.claim_fd >= 0) mps_linux_gpio_write_claim(&gpio, false);
  mps_linux_spi_close(&spi);
  mps_linux_gpio_close(&gpio);
  return exit_code;
}
