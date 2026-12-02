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

static const uint8_t reliable_test_frame[] =
{
  0x4D, 0x50, 0x01, 0x01,
  0x00, 0x01, 0x00, 0x01,
  0x00, 0x01, 0xCD, 0x65
};

static int wait_ms(uint32_t milliseconds)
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

int main(void)
{
  mps_linux_spi_t spi = {.fd = -1};
  mps_linux_gpio_t gpio = {.ready_fd = -1, .claim_fd = -1};
  mps_linux_transport_t transport;
  uint16_t rx_length;
  uint8_t retry;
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
  if (wait_ms(5) < 0) goto cleanup;

  if (mps_linux_transport_exchange(&transport,
                                   reliable_test_frame,
                                   sizeof(reliable_test_frame),
                                   true,
                                   &rx_length) < 0)
  {
    perror("send initial Reliable frame");
    goto cleanup;
  }

  for (retry = 1; retry <= MPS_LINUX_MAX_RETRIES; retry++)
  {
    uint32_t backoff_ms = MPS_LINUX_RETRY_BACKOFF_BASE_MS << (retry - 1);

    if (wait_ms(MPS_LINUX_ACK_TIMEOUT_MS + 10) < 0) goto cleanup;

    if (mps_linux_transport_exchange(&transport, NULL, 0, false, &rx_length) < 0)
    {
      perror("enter retry backoff");
      goto cleanup;
    }

    if (!transport.retry_backoff || transport.retry_count != retry)
    {
      fprintf(stderr,
              "retry %u backoff invalid: backoff=%u retry_count=%u\n",
              (unsigned int)retry,
              transport.retry_backoff ? 1U : 0U,
              (unsigned int)transport.retry_count);
      goto cleanup;
    }

    if (wait_ms(backoff_ms + 5) < 0) goto cleanup;

    if (mps_linux_transport_exchange(&transport, NULL, 0, false, &rx_length) < 0)
    {
      perror("perform retransmit");
      goto cleanup;
    }

    if (transport.header_tx[3] !=
            (MPS_LINK_FLAG_HAS_DATA | MPS_LINK_FLAG_RETRANSMIT) ||
        transport.pending_tx_seq != 1 ||
        transport.retry_count != retry)
    {
      fprintf(stderr,
              "retry %u transmission invalid: flags=0x%02X seq=%u retry_count=%u\n",
              (unsigned int)retry,
              transport.header_tx[3],
              (unsigned int)transport.pending_tx_seq,
              (unsigned int)transport.retry_count);
      goto cleanup;
    }

    printf("retry %u passed: tx_seq=1 backoff=%u ms\n",
           (unsigned int)retry,
           (unsigned int)backoff_ms);
  }

  if (wait_ms(MPS_LINUX_ACK_TIMEOUT_MS + 10) < 0) goto cleanup;

  errno = 0;
  if (mps_linux_transport_exchange(&transport, NULL, 0, false, &rx_length) == 0 ||
      errno != ETIMEDOUT)
  {
    fprintf(stderr,
            "expected retry exhaustion: result errno=%d exhausted=%u\n",
            errno,
            transport.retry_exhausted ? 1U : 0U);
    goto cleanup;
  }

  if (!transport.retry_exhausted ||
      transport.retry_count != MPS_LINUX_MAX_RETRIES ||
      transport.pending_tx_seq != 1)
  {
    fputs("retry exhaustion state invalid\n", stderr);
    goto cleanup;
  }

  puts("PASS retry exhaustion: tx_seq=1, retries=3, backoff=20/40/80ms, errno=ETIMEDOUT");
  exit_code = 0;

cleanup:
  if (gpio.claim_fd >= 0) mps_linux_gpio_write_claim(&gpio, false);
  mps_linux_spi_close(&spi);
  mps_linux_gpio_close(&gpio);
  return exit_code;
}
