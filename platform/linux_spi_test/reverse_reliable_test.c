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

#if defined(MPS_TEST_SUPPRESS_ALL_OUTGOING_ACKS) || \
    defined(MPS_TEST_SUPPRESS_OUTGOING_ACK_UNTIL_RETRANSMIT)
static int monotonic_ms(uint64_t *out_ms)
{
  struct timespec now;

  if (clock_gettime(CLOCK_MONOTONIC, &now) < 0) return -1;
  *out_ms = (uint64_t)now.tv_sec * 1000 + (uint64_t)now.tv_nsec / 1000000;
  return 0;
}
#endif

static bool valid_state_led(const mps_linux_transport_t *transport, uint16_t rx_length)
{
  mps_frame_view_t frame_view;

  if (mps_frame_decode_bytes(transport->payload_rx, rx_length, &frame_view) != MPS_FRAME_DECODE_OK) return false;
  return frame_view.topic_id == 0x0002 &&
         frame_view.payload_length == 1 &&
         frame_view.payload[0] == 1;
}

int main(void)
{
  mps_linux_spi_t spi = {.fd = -1};
  mps_linux_gpio_t gpio = {.ready_fd = -1, .claim_fd = -1};
  mps_linux_transport_t transport;
  uint16_t rx_length;
  int exit_code = 1;
#if defined(MPS_TEST_SUPPRESS_ALL_OUTGOING_ACKS) || \
    defined(MPS_TEST_SUPPRESS_OUTGOING_ACK_UNTIL_RETRANSMIT)
  uint64_t start_ms;
  uint64_t current_ms;
#endif
#if defined(MPS_TEST_SUPPRESS_ALL_OUTGOING_ACKS)
  uint8_t retransmit_count = 0;
#endif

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

  if (mps_linux_transport_exchange(&transport, NULL, 0, false, &rx_length) < 0)
  {
    perror("receive STM32 Reliable frame");
    goto cleanup;
  }
  if (rx_length != 12 || !valid_state_led(&transport, rx_length) || transport.last_rx_seq != 1)
  {
    fputs("invalid initial STM32 Reliable frame\n", stderr);
    goto cleanup;
  }

#if defined(MPS_TEST_SUPPRESS_ALL_OUTGOING_ACKS)
  if (monotonic_ms(&start_ms) < 0) goto cleanup;
  do
  {
    if (wait_ms(5) < 0) goto cleanup;
    if (mps_linux_transport_exchange(&transport, NULL, 0, false, &rx_length) < 0)
    {
      perror("poll STM32 retransmit");
      goto cleanup;
    }
    if (transport.header_rx[3] ==
        (MPS_LINK_FLAG_HAS_DATA | MPS_LINK_FLAG_RETRANSMIT))
    {
      retransmit_count++;
    }
    if (monotonic_ms(&current_ms) < 0) goto cleanup;
  }
  while ((current_ms - start_ms) < 1150);

  if (retransmit_count != MPS_LINUX_MAX_RETRIES)
  {
    fprintf(stderr, "expected 3 STM32 retransmits, got %u\n", (unsigned int)retransmit_count);
    goto cleanup;
  }
  puts("PASS STM32 retry exhaustion: tx_seq=1, retries=3, backoff=20/40/80ms");
#elif defined(MPS_TEST_SUPPRESS_OUTGOING_ACK_UNTIL_RETRANSMIT)
  if (monotonic_ms(&start_ms) < 0) goto cleanup;
  while (true)
  {
    if (wait_ms(5) < 0) goto cleanup;
    if (mps_linux_transport_exchange(&transport, NULL, 0, false, &rx_length) < 0)
    {
      perror("poll STM32 retransmit");
      goto cleanup;
    }
    if (transport.header_rx[3] ==
        (MPS_LINK_FLAG_HAS_DATA | MPS_LINK_FLAG_RETRANSMIT))
    {
      break;
    }
    if (monotonic_ms(&current_ms) < 0) goto cleanup;
    if ((current_ms - start_ms) > 600)
    {
      fputs("STM32 retransmit timeout\n", stderr);
      goto cleanup;
    }
  }

  if (transport.last_rx_seq != 1 || rx_length != 0)
  {
    fputs("STM32 retransmit was not classified as REPEAT\n", stderr);
    goto cleanup;
  }

  if (wait_ms(5) < 0) goto cleanup;
  if (mps_linux_transport_exchange(&transport, NULL, 0, false, &rx_length) < 0)
  {
    perror("send ACK after STM32 retransmit");
    goto cleanup;
  }
  puts("PASS STM32 retransmit: tx_seq=1 remains REPEAT and Linux returns ack_seq=1");
#else
  if (wait_ms(5) < 0) goto cleanup;
  if (mps_linux_transport_exchange(&transport, NULL, 0, false, &rx_length) < 0)
  {
    perror("send ACK to STM32");
    goto cleanup;
  }
  puts("PASS Reliable STM32->Linux: tx_seq=1 ack_seq=1");
#endif

  exit_code = 0;

cleanup:
  if (gpio.claim_fd >= 0) mps_linux_gpio_write_claim(&gpio, false);
  mps_linux_spi_close(&spi);
  mps_linux_gpio_close(&gpio);
  return exit_code;
}
