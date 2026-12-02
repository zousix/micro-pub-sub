#define _POSIX_C_SOURCE 200809L

#include "mps_crc16.h"
#include "mps_linux_gpio.h"
#include "mps_linux_spi.h"
#include "mps_linux_transport.h"

#include <errno.h>
#include <linux/spi/spidev.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SPI_DEVICE "/dev/spidev2.0"
#define READY_GPIO 8
#define CLAIM_GPIO 9
#define GPIO_TIMEOUT_MS 100
#define MAX_FRAME_LENGTH 267
#define MAX_SAMPLES 4096
#define DEFAULT_ITERATIONS 200U
#define WARMUP_ITERATIONS 10U

//一次事务的完整延迟样本，单位微秒。
static uint64_t latency_us[MAX_SAMPLES];

//最大业务帧：Topic=ota/data，Payload=256字节，用于吞吐测量。
static uint8_t max_frame[MAX_FRAME_LENGTH];

//构造267字节最大业务帧，Tail CRC覆盖除自身外的全部字节。
static void build_max_frame(void)
{
  uint16_t crc;
  uint16_t index;

  memset(max_frame, 0, sizeof(max_frame));
  max_frame[0] = 0x4D;
  max_frame[1] = 0x50;
  max_frame[2] = 0x01;
  max_frame[3] = 0x01;
  max_frame[5] = 0x08;
  max_frame[8] = 0x01;

  //ota/data元数据使用session_id=1、offset=0，随后填充248字节递增测试数据。
  max_frame[9] = 0x01;
  for (index = 0; index < 248; index++)
  {
    max_frame[17 + index] = (uint8_t)index;
  }

  crc = mps_crc16_ccitt_false(max_frame, MAX_FRAME_LENGTH - 2);
  max_frame[MAX_FRAME_LENGTH - 2] = (uint8_t)(crc & 0xFF);
  max_frame[MAX_FRAME_LENGTH - 1] = (uint8_t)(crc >> 8);
}

//读取单调时钟微秒值，用于测量单次事务耗时。
static uint64_t monotonic_us(void)
{
  struct timespec now;

  clock_gettime(CLOCK_MONOTONIC, &now);
  return (uint64_t)now.tv_sec * 1000000ULL + (uint64_t)now.tv_nsec / 1000ULL;
}

//给STM32主循环留出返回IDLE的时间。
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

static int compare_u64(const void *left, const void *right)
{
  uint64_t a = *(const uint64_t *)left;
  uint64_t b = *(const uint64_t *)right;

  if (a < b) return -1;
  if (a > b) return 1;
  return 0;
}

//输出一组延迟样本的平均值、P95、P99和最大值，并返回平均值。
static double report_latency(const char *label, uint32_t count)
{
  uint64_t sum = 0;
  uint32_t index;

  qsort(latency_us, count, sizeof(latency_us[0]), compare_u64);
  for (index = 0; index < count; index++)
  {
    sum += latency_us[index];
  }

  printf("%s: min=%llu avg=%llu p50=%llu p95=%llu p99=%llu max=%llu us\n",
         label,
         (unsigned long long)latency_us[0],
         (unsigned long long)(sum / count),
         (unsigned long long)latency_us[count / 2],
         (unsigned long long)latency_us[(uint32_t)((uint64_t)count * 95U / 100U)],
         (unsigned long long)latency_us[(uint32_t)((uint64_t)count * 99U / 100U)],
         (unsigned long long)latency_us[count - 1]);

  return (double)sum / (double)count;
}

//连续执行count次链路头和Payload交换，记录每次成功事务的延迟。
//单次超时不终止测试，而是计数并给STM32留出恢复时间后继续。
static uint32_t measure_transactions(mps_linux_transport_t *transport,
                                     const uint8_t *tx_frame,
                                     uint16_t tx_length,
                                     uint32_t count,
                                     uint32_t *out_failures)
{
  uint64_t begin;
  uint16_t rx_length;
  uint32_t index;
  uint32_t success = 0;
  uint32_t failures = 0;
  uint32_t consecutive_failures = 0;

  for (index = 0; index < count; index++)
  {
    //事务之间必须留出STM32从WAIT_CLAIM_RELEASE回到IDLE的时间，
    //该间隔不计入本次事务耗时。
    if (wait_ms(5) < 0) break;

    begin = monotonic_us();
    if (mps_linux_transport_exchange(transport, tx_frame, tx_length, false, &rx_length) < 0)
    {
      failures++;
      consecutive_failures++;
      if (consecutive_failures >= 5)
      {
        fprintf(stderr, "aborting phase after %u consecutive failures: %s\n",
                consecutive_failures, strerror(errno));
        break;
      }

      //等STM32退出RECOVERY并返回IDLE后再继续下一笔。
      if (wait_ms(200) < 0) break;
      continue;
    }
    consecutive_failures = 0;
    latency_us[success] = monotonic_us() - begin;
    success++;
  }

  *out_failures = failures;
  return success;
}

int main(int argc, char **argv)
{
  mps_linux_spi_t spi = {.fd = -1};
  mps_linux_gpio_t gpio = {.ready_fd = -1, .claim_fd = -1};
  mps_linux_transport_t transport;
  uint32_t speed_hz;
  uint32_t iterations = DEFAULT_ITERATIONS;
  uint32_t header_count;
  uint32_t payload_count;
  uint32_t header_failures = 0;
  uint32_t payload_failures = 0;
  uint32_t index;
  double header_avg;
  double payload_avg;
  int exit_code = 1;

  if (argc < 2)
  {
    fprintf(stderr, "usage: %s <speed_hz> [iterations]\n", argv[0]);
    return 2;
  }

  speed_hz = (uint32_t)strtoul(argv[1], NULL, 10);
  if (argc >= 3)
  {
    iterations = (uint32_t)strtoul(argv[2], NULL, 10);
  }

  if (speed_hz == 0 || iterations == 0 || iterations > MAX_SAMPLES)
  {
    fprintf(stderr, "invalid speed or iterations\n");
    return 2;
  }

  build_max_frame();

  if (mps_linux_gpio_open(&gpio, READY_GPIO, CLAIM_GPIO) < 0)
  {
    perror("open READY/CLAIM GPIO");
    return 1;
  }
  if (mps_linux_spi_open(&spi, SPI_DEVICE, speed_hz, SPI_MODE_0) < 0)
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

  printf("speed_hz=%u session_id=%u iterations=%u\n",
         (unsigned int)spi.speed_hz,
         (unsigned int)transport.session_id,
         (unsigned int)iterations);

  //预热：让STM32完成会话稳定，排除首次事务的额外开销。
  for (index = 0; index < WARMUP_ITERATIONS; index++)
  {
    uint16_t rx_length;
    if (wait_ms(2) < 0) goto cleanup;
    if (mps_linux_transport_exchange(&transport, NULL, 0, false, &rx_length) < 0)
    {
      perror("warmup transaction");
      goto cleanup;
    }
  }

  //阶段1：纯链路头事务，测量握手加24字节交换的完整往返延迟。
  header_count = measure_transactions(&transport, NULL, 0, iterations, &header_failures);
  if (header_count == 0) goto cleanup;
  header_avg = report_latency("header_only", header_count);

  if (wait_ms(5) < 0) goto cleanup;

  //阶段2：最大267字节Best Effort负载，测量事务延迟和有效吞吐。
  payload_count = measure_transactions(&transport, max_frame, MAX_FRAME_LENGTH, iterations, &payload_failures);
  if (payload_count == 0) goto cleanup;
  payload_avg = report_latency("max_payload", payload_count);

  //有效吞吐只统计Payload字节，不计链路头、Padding和GPIO握手时间。
  printf("RESULT,speed_hz=%u,header_avg_us=%.1f,header_fail=%u,max_payload_avg_us=%.1f,"
         "max_payload_fail=%u,effective_payload_kibps=%.2f\n",
         (unsigned int)spi.speed_hz,
         header_avg,
         (unsigned int)header_failures,
         payload_avg,
         (unsigned int)payload_failures,
         ((double)(MAX_FRAME_LENGTH - 11) * 1000000.0) / (payload_avg * 1024.0));

  exit_code = 0;

cleanup:
  if (gpio.claim_fd >= 0) mps_linux_gpio_write_claim(&gpio, false);
  mps_linux_spi_close(&spi);
  mps_linux_gpio_close(&gpio);
  return exit_code;
}
