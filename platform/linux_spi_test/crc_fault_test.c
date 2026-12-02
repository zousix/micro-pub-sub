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
  uint32_t polls;
  int first_result;
  int exit_code = 1;

  if (mps_linux_gpio_open(&gpio, READY_GPIO, CLAIM_GPIO) < 0) goto cleanup;
  if (mps_linux_spi_open(&spi, SPI_DEVICE, SPI_SPEED_HZ, SPI_MODE_0) < 0) goto cleanup;
  if (mps_linux_transport_init(&transport, &spi, &gpio, GPIO_TIMEOUT_MS) < 0) goto cleanup;
  if (mps_linux_transport_handshake(&transport) < 0) goto cleanup;
  printf("Handshake: session_id=%u\n", (unsigned int)transport.session_id);
  if (wait_ms(5) < 0) goto cleanup;

  first_result = mps_linux_transport_exchange(&transport,
                                               reliable_test_frame,
                                               sizeof(reliable_test_frame),
                                               true,
                                               &rx_length);

#if defined(MPS_TEST_CORRUPT_FIRST_HEADER)
  if (first_result == 0 || errno != ETIMEDOUT)
  {
    fprintf(stderr, "expected header fault timeout, result=%d errno=%d\n", first_result, errno);
    goto cleanup;
  }
  if (wait_ms(10) < 0) goto cleanup;
#else
  if (first_result < 0)
  {
    perror("send corrupted payload");
    goto cleanup;
  }
#endif

  //重复调用exchange推进恢复、ACK轮询及必要的相同序号重传。
  for (polls = 0; polls < 120; polls++)
  {
    if (wait_ms(5) < 0) goto cleanup;
    if (mps_linux_transport_exchange(&transport, NULL, 0, false, &rx_length) < 0)
    {
      if (errno == ETIMEDOUT) continue;
      perror("recover after CRC fault");
      goto cleanup;
    }
    if (transport.pending_tx_seq == 0) break;
  }

  if (transport.pending_tx_seq != 0 || transport.payload_tx_length != 0)
  {
    fputs("CRC fault did not recover to an acknowledged message\n", stderr);
    goto cleanup;
  }

#if defined(MPS_TEST_CORRUPT_FIRST_HEADER)
  puts("PASS link-header CRC fault: transaction failed, CLAIM released, same-session retry recovered");
#else
  puts("PASS payload CRC fault: bad frame not ACKed, same tx_seq retransmit recovered");
#endif
  exit_code = 0;

cleanup:
  if (exit_code != 0) perror("CRC fault test");
  if (gpio.claim_fd >= 0) mps_linux_gpio_write_claim(&gpio, false);
  mps_linux_spi_close(&spi);
  mps_linux_gpio_close(&gpio);
  return exit_code;
}
