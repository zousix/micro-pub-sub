#define _POSIX_C_SOURCE 200809L

#include "mps_linux_gpio.h"
#include "mps_linux_spi.h"
#include "mps_linux_transport.h"

#include <errno.h>
#include <linux/spi/spidev.h>
#include <signal.h>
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

//Reliable测试帧：control/led=1，完整帧长度12字节。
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

//wedge模式：建立会话后拉高CLAIM并等STM32进入等待阶段，然后以SIGKILL自杀。
//不做任何清理，CLAIM停在现场，模拟Linux进程在CLAIM=1时被强杀。
static int run_wedge(mps_linux_gpio_t *gpio, mps_linux_transport_t *transport)
{
  if (mps_linux_transport_handshake(transport) < 0)
  {
    perror("wedge handshake");
    return 1;
  }

  if (mps_linux_gpio_write_claim(gpio, true) < 0)
  {
    perror("wedge raise CLAIM");
    return 1;
  }

  if (mps_linux_gpio_wait_ready(gpio, true, GPIO_TIMEOUT_MS) < 0)
  {
    perror("wedge wait READY");
    return 1;
  }

  printf("WEDGE session_id=%u CLAIM=1 READY=1, killing process with SIGKILL\n",
         (unsigned int)transport->session_id);
  fflush(stdout);

  //不释放CLAIM、不关闭文件，直接强杀当前进程。
  if (raise(SIGKILL) != 0)
  {
    perror("wedge raise SIGKILL");
    return 1;
  }

  return 1;
}

//verify模式：上一进程强杀后重新握手并完成一次Reliable收发闭环。
static int run_verify(mps_linux_transport_t *transport)
{
  uint16_t rx_length;

  if (mps_linux_transport_handshake(transport) < 0)
  {
    perror("handshake after killed process");
    return 1;
  }

  printf("Handshake: session_id=%u\n", (unsigned int)transport->session_id);
  if (wait_ms(5) < 0) return 1;

  if (mps_linux_transport_exchange(transport,
                                   reliable_test_frame,
                                   sizeof(reliable_test_frame),
                                   true,
                                   &rx_length) < 0)
  {
    perror("send after recovered session");
    return 1;
  }

  if (wait_ms(5) < 0) return 1;

  if (mps_linux_transport_exchange(transport, NULL, 0, false, &rx_length) < 0)
  {
    perror("poll ACK after recovery");
    return 1;
  }

  if (transport->pending_tx_seq != 0 || transport->payload_tx_length != 0)
  {
    fputs("Reliable state was not cleared after kill recovery\n", stderr);
    return 1;
  }

  puts("PASS kill recovery: CLAIM released, new session, Reliable ACK closed");
  return 0;
}

int main(int argc, char **argv)
{
  mps_linux_spi_t spi = {.fd = -1};
  mps_linux_gpio_t gpio = {.ready_fd = -1, .claim_fd = -1};
  mps_linux_transport_t transport;
  bool wedge;
  int exit_code = 1;

  if (argc < 2 || (strcmp(argv[1], "wedge") != 0 && strcmp(argv[1], "verify") != 0))
  {
    fprintf(stderr, "usage: %s <wedge|verify>\n", argv[0]);
    return 2;
  }
  wedge = (strcmp(argv[1], "wedge") == 0);

  if (mps_linux_gpio_open(&gpio, READY_GPIO, CLAIM_GPIO) < 0)
  {
    perror("open READY/CLAIM GPIO");
    return 1;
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

  if (wedge)
  {
    //wedge路径正常情况下不会返回，进程已在CLAIM=1时被SIGKILL终止。
    exit_code = run_wedge(&gpio, &transport);
  }
  else
  {
    exit_code = run_verify(&transport);
  }

cleanup:
  if (gpio.claim_fd >= 0) mps_linux_gpio_write_claim(&gpio, false);
  mps_linux_spi_close(&spi);
  mps_linux_gpio_close(&gpio);
  return exit_code;
}
