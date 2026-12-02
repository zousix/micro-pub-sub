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
  uint32_t old_session_id;
  uint16_t rx_length;
  int stale_result;
  int exit_code = 1;

  if (mps_linux_gpio_open(&gpio, READY_GPIO, CLAIM_GPIO) < 0) goto cleanup;
  if (mps_linux_spi_open(&spi, SPI_DEVICE, SPI_SPEED_HZ, SPI_MODE_0) < 0) goto cleanup;
  if (mps_linux_transport_init(&transport, &spi, &gpio, GPIO_TIMEOUT_MS) < 0) goto cleanup;
  if (mps_linux_transport_handshake(&transport) < 0) goto cleanup;

  old_session_id = transport.session_id;
  printf("READY_FOR_STM32_RESET old_session_id=%u\n", (unsigned int)old_session_id);
  fflush(stdout);

  //给外部自动化留出执行STM32复位的时间窗。
  if (wait_ms(8000) < 0) goto cleanup;

  errno = 0;
  stale_result = mps_linux_transport_exchange(&transport, NULL, 0, false, &rx_length);
  if (stale_result == 0)
  {
    mps_link_header_t stale_header;
    if (mps_link_header_decode(transport.header_rx, &stale_header) == MPS_LINK_DECODE_OK)
    {
      fprintf(stderr,
              "old session accepted: flags=0x%02X received_session=%u expected_old=%u\n",
              stale_header.flags,
              (unsigned int)stale_header.session_id,
              (unsigned int)old_session_id);
    }
    else
    {
      fputs("old session was incorrectly accepted after STM32 reset\n", stderr);
    }
    goto cleanup;
  }

  if (wait_ms(20) < 0) goto cleanup;
  if (mps_linux_transport_handshake(&transport) < 0)
  {
    perror("re-establish session after STM32 reset");
    goto cleanup;
  }
  if (transport.session_id == old_session_id)
  {
    fputs("STM32 reset reused old session_id\n", stderr);
    goto cleanup;
  }

  if (wait_ms(5) < 0) goto cleanup;
  if (mps_linux_transport_exchange(&transport,
                                   reliable_test_frame,
                                   sizeof(reliable_test_frame),
                                   true,
                                   &rx_length) < 0) goto cleanup;
  if (wait_ms(5) < 0) goto cleanup;
  if (mps_linux_transport_exchange(&transport, NULL, 0, false, &rx_length) < 0) goto cleanup;
  if (transport.pending_tx_seq != 0) goto cleanup;

  printf("PASS STM32 restart: old_session=%u rejected, new_session=%u Reliable recovered\n",
         (unsigned int)old_session_id,
         (unsigned int)transport.session_id);
  exit_code = 0;

cleanup:
  if (exit_code != 0) perror("STM32 restart test");
  if (gpio.claim_fd >= 0) mps_linux_gpio_write_claim(&gpio, false);
  mps_linux_spi_close(&spi);
  mps_linux_gpio_close(&gpio);
  return exit_code;
}
