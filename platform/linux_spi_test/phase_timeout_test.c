#define _POSIX_C_SOURCE 200809L

#include "mps_link_header.h"
#include "mps_linux_gpio.h"
#include "mps_linux_spi.h"
#include "mps_linux_transport.h"

#include <errno.h>
#include <linux/spi/spidev.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define SPI_DEVICE "/dev/spidev2.0"
#define SPI_SPEED_HZ 100000
#define READY_GPIO 8
#define CLAIM_GPIO 9
#define GPIO_TIMEOUT_MS 100
#define TEST_SPI_PHASE_TIMEOUT_MS 100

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

static int begin_payload_without_clock(mps_linux_transport_t *transport)
{
  mps_link_header_t header = {0};
  uint8_t header_rx[MPS_LINK_HEADER_SIZE];

  header.flags = MPS_LINK_FLAG_HAS_DATA;
  header.valid_length = 12;
  header.wire_length = 12;
  header.session_id = transport->session_id;
  if (!mps_link_header_encode(&header, transport->header_tx)) return -1;

  if (mps_linux_gpio_write_claim(transport->gpio, true) < 0) return -1;
  if (mps_linux_gpio_wait_ready(transport->gpio, true, GPIO_TIMEOUT_MS) < 0) return -1;
  if (mps_linux_spi_transfer(transport->spi, transport->header_tx, header_rx, MPS_LINK_HEADER_SIZE) < 0) return -1;
  if (mps_linux_gpio_wait_ready(transport->gpio, false, GPIO_TIMEOUT_MS) < 0) return -1;
  if (mps_linux_gpio_wait_ready(transport->gpio, true, GPIO_TIMEOUT_MS) < 0) return -1;
  return 0;
}

static int verify_normal_exchange(mps_linux_transport_t *transport)
{
  mps_link_header_t tx_header = {0};
  mps_link_header_t rx_header;

  if (wait_ms(500) < 0) return -1;
  tx_header.session_id = transport->session_id;
  if (!mps_link_header_encode(&tx_header, transport->header_tx)) return -1;
  if (mps_linux_gpio_write_claim(transport->gpio, true) < 0) return -1;
  if (mps_linux_gpio_wait_ready(transport->gpio, true, GPIO_TIMEOUT_MS) < 0)
  {
    fputs("recovery verify: READY did not become high\n", stderr);
    return -1;
  }
  if (mps_linux_spi_transfer(transport->spi,
                             transport->header_tx,
                             transport->header_rx,
                             MPS_LINK_HEADER_SIZE) < 0) return -1;
  if (mps_linux_gpio_wait_ready(transport->gpio, false, GPIO_TIMEOUT_MS) < 0)
  {
    fputs("recovery verify: READY did not return low\n", stderr);
    return -1;
  }
  if (mps_linux_gpio_write_claim(transport->gpio, false) < 0) return -1;
  if (mps_link_header_decode(transport->header_rx, &rx_header) != MPS_LINK_DECODE_OK)
  {
    errno = EBADMSG;
    return -1;
  }
  if (rx_header.session_id != transport->session_id || rx_header.flags != 0)
  {
    errno = EPROTO;
    return -1;
  }
  return 0;
}

int main(void)
{
  mps_linux_spi_t spi = {.fd = -1};
  mps_linux_gpio_t gpio = {.ready_fd = -1, .claim_fd = -1};
  mps_linux_transport_t transport;
  bool ready;
  int exit_code = 1;
  const char *stage = "initialization";

  if (mps_linux_gpio_open(&gpio, READY_GPIO, CLAIM_GPIO) < 0) goto cleanup;
  if (mps_linux_spi_open(&spi, SPI_DEVICE, SPI_SPEED_HZ, SPI_MODE_0) < 0) goto cleanup;
  if (mps_linux_transport_init(&transport, &spi, &gpio, GPIO_TIMEOUT_MS) < 0) goto cleanup;
  if (mps_linux_transport_handshake(&transport) < 0) goto cleanup;
  printf("Handshake: session_id=%u\n", (unsigned int)transport.session_id);
  if (wait_ms(10) < 0) goto cleanup;

  //链路头DMA已准备但Linux不提供时钟，STM32应在100ms后撤销READY。
  stage = "header phase timeout";
  if (mps_linux_gpio_write_claim(&gpio, true) < 0) goto cleanup;
  if (mps_linux_gpio_wait_ready(&gpio, true, GPIO_TIMEOUT_MS) < 0) goto cleanup;
  fputs("header timeout: READY became high\n", stderr);
  if (wait_ms(TEST_SPI_PHASE_TIMEOUT_MS + 30) < 0) goto cleanup;
  if (mps_linux_gpio_read_ready(&gpio, &ready) < 0 || ready) goto cleanup;
  fputs("header timeout: READY returned low\n", stderr);
  if (mps_linux_gpio_write_claim(&gpio, false) < 0) goto cleanup;
  fputs("header timeout: CLAIM released\n", stderr);
  if (verify_normal_exchange(&transport) < 0) goto cleanup;
  puts("header phase timeout recovered");

  //链路头完成后不提供Payload时钟，STM32应在100ms后恢复。
  stage = "payload phase timeout";
  if (begin_payload_without_clock(&transport) < 0) goto cleanup;
  if (wait_ms(TEST_SPI_PHASE_TIMEOUT_MS + 30) < 0) goto cleanup;
  if (mps_linux_gpio_read_ready(&gpio, &ready) < 0 || ready) goto cleanup;
  if (mps_linux_gpio_write_claim(&gpio, false) < 0) goto cleanup;
  if (verify_normal_exchange(&transport) < 0) goto cleanup;
  puts("payload phase timeout recovered");

  //Payload DMA已准备时提前释放CLAIM，STM32应立即撤销READY并恢复。
  stage = "early CLAIM release";
  if (begin_payload_without_clock(&transport) < 0) goto cleanup;
  if (mps_linux_gpio_write_claim(&gpio, false) < 0) goto cleanup;
  if (wait_ms(10) < 0) goto cleanup;
  if (mps_linux_gpio_read_ready(&gpio, &ready) < 0 || ready) goto cleanup;
  if (verify_normal_exchange(&transport) < 0) goto cleanup;
  puts("early CLAIM release recovered");

  puts("PASS phase timeout recovery: header, payload, early CLAIM release");
  exit_code = 0;

cleanup:
  if (exit_code != 0) fprintf(stderr, "%s: %s\n", stage, strerror(errno));
  if (gpio.claim_fd >= 0) mps_linux_gpio_write_claim(&gpio, false);
  mps_linux_spi_close(&spi);
  mps_linux_gpio_close(&gpio);
  return exit_code;
}
