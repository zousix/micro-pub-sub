#define _POSIX_C_SOURCE 200809L

#include "mps_frame.h"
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

static const uint8_t linux_reliable_frame[] =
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
  mps_frame_view_t frame_view;
  uint16_t rx_length;
  int exit_code = 1;

  if (mps_linux_gpio_open(&gpio, READY_GPIO, CLAIM_GPIO) < 0) goto cleanup;
  if (mps_linux_spi_open(&spi, SPI_DEVICE, SPI_SPEED_HZ, SPI_MODE_0) < 0) goto cleanup;
  if (mps_linux_transport_init(&transport, &spi, &gpio, GPIO_TIMEOUT_MS) < 0) goto cleanup;
  if (mps_linux_transport_handshake(&transport) < 0) goto cleanup;
  printf("Handshake: session_id=%u\n", (unsigned int)transport.session_id);

  if (wait_ms(5) < 0) goto cleanup;
  if (mps_linux_transport_exchange(&transport,
                                   linux_reliable_frame,
                                   sizeof(linux_reliable_frame),
                                   true,
                                   &rx_length) < 0)
  {
    perror("simultaneous Reliable payload");
    goto cleanup;
  }

  if (rx_length != 12 ||
      mps_frame_decode_bytes(transport.payload_rx, rx_length, &frame_view) != MPS_FRAME_DECODE_OK ||
      frame_view.topic_id != 0x0002 ||
      frame_view.payload_length != 1 ||
      frame_view.payload[0] != 1 ||
      transport.pending_tx_seq != 1 ||
      transport.last_rx_seq != 1)
  {
    fputs("simultaneous Reliable payload state invalid\n", stderr);
    goto cleanup;
  }

  if (wait_ms(5) < 0) goto cleanup;
  if (mps_linux_transport_exchange(&transport, NULL, 0, false, &rx_length) < 0)
  {
    perror("simultaneous Reliable ACK");
    goto cleanup;
  }

  if (transport.pending_tx_seq != 0 ||
      transport.payload_tx_length != 0 ||
      transport.last_rx_seq != 1)
  {
    fputs("simultaneous Reliable ACK cleanup invalid\n", stderr);
    goto cleanup;
  }

  puts("PASS simultaneous Reliable: both tx_seq=1, both ack_seq=1");
  exit_code = 0;

cleanup:
  if (exit_code != 0) perror("simultaneous Reliable test");
  if (gpio.claim_fd >= 0) mps_linux_gpio_write_claim(&gpio, false);
  mps_linux_spi_close(&spi);
  mps_linux_gpio_close(&gpio);
  return exit_code;
}
