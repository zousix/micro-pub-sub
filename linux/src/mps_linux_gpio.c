#define _POSIX_C_SOURCE 200809L

#include "mps_linux_gpio.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

//向Linux sysfs文件写入一段文字。
static int write_text(const char *path, const char *text)
{
  int fd;
  size_t length;
  ssize_t written;

  fd = open(path, O_WRONLY);
  if (fd < 0) return -1;

  length = strlen(text);
  written = write(fd, text, length);
  close(fd);

  if (written < 0) return -1;
  if ((size_t)written != length)
  {
    errno = EIO;
    return -1;
  }

  return 0;
}

//配置GPIO事件边沿，由内核记录READY阶段结束通知。
static int gpio_edge(uint32_t number, const char *edge)
{
  char path[64]; //GPIO事件配置文件路径

  snprintf(path, sizeof(path), "/sys/class/gpio/gpio%u/edge", number);
  return write_text(path, edge);
}

//导出指定编号的GPIO，已经导出也视为成功。
static int gpio_export(uint32_t number)
{
  char text[16];

  snprintf(text, sizeof(text), "%u", (unsigned int)number);
  if (write_text("/sys/class/gpio/export", text) == 0 || errno == EBUSY) return 0;

  return -1;
}

//设置指定GPIO的方向和初始电平。
static int gpio_direction(uint32_t number, const char *direction)
{
  char path[64];

  snprintf(path, sizeof(path), "/sys/class/gpio/gpio%u/direction", (unsigned int)number);
  return write_text(path, direction);
}

//初始化READY输入和CLAIM输出。
int mps_linux_gpio_open(mps_linux_gpio_t *gpio, uint32_t ready_number, uint32_t claim_number)
{
  char path[64];

  if (gpio == NULL || ready_number == claim_number)
  {
    errno = EINVAL;
    return -1;
  }

  gpio->ready_fd = -1;
  gpio->claim_fd = -1;

  if (gpio_export(ready_number) < 0) return -1;
  if (gpio_export(claim_number) < 0) return -1;

  if (gpio_direction(ready_number, "in") < 0) return -1;
  if (gpio_edge(ready_number, "falling") < 0) return -1;
  if (gpio_direction(claim_number, "low") < 0) return -1;

  //打开READY文件，用于读取电平。
  snprintf(path, sizeof(path), "/sys/class/gpio/gpio%u/value", (unsigned int)ready_number);
  gpio->ready_fd = open(path, O_RDONLY);
  if (gpio->ready_fd < 0) return -1;

  //打开CLAIM文件，用于设置电平。
  snprintf(path, sizeof(path), "/sys/class/gpio/gpio%u/value", (unsigned int)claim_number);
  gpio->claim_fd = open(path, O_WRONLY);
  if (gpio->claim_fd < 0)
  {
    int saved_errno = errno;
    close(gpio->ready_fd);
    gpio->ready_fd = -1;
    errno = saved_errno;
    return -1;
  }

  return 0;
}

//读取STM32的READY电平。
int mps_linux_gpio_read_ready(mps_linux_gpio_t *gpio, bool *ready)
{
  char value;
  ssize_t length;

  if (gpio == NULL || ready == NULL || gpio->ready_fd < 0)
  {
    errno = EINVAL;
    return -1;
  }

  if (lseek(gpio->ready_fd, 0, SEEK_SET) < 0) return -1;

  length = read(gpio->ready_fd, &value, 1);
  if (length < 0) return -1;

  if (length != 1 || (value != '0' && value != '1'))
  {
    errno = EIO;
    return -1;
  }

  *ready = (value == '1');
  return 0;
}

//设置Linux的CLAIM电平。
int mps_linux_gpio_write_claim(mps_linux_gpio_t *gpio, bool claim)
{
  char value = claim ? '1' : '0';
  ssize_t length;

  if (gpio == NULL || gpio->claim_fd < 0)
  {
    errno = EINVAL;
    return -1;
  }

  if (lseek(gpio->claim_fd, 0, SEEK_SET) < 0) return -1;

  length = write(gpio->claim_fd, &value, 1);
  if (length < 0) return -1;

  if (length != 1)
  {
    errno = EIO;
    return -1;
  }

  return 0;
}

//等待READY达到指定电平，超时返回失败；timeout_ms为0时只检查一次。
int mps_linux_gpio_wait_ready(mps_linux_gpio_t *gpio, bool expected, uint32_t timeout_ms)
{
  bool ready;
  struct timespec start;
  struct timespec now;
  struct timespec interval = {0, 1000000}; //每次等待约1毫秒
  int64_t elapsed_ns;

  if (gpio == NULL || gpio->ready_fd < 0)
  {
    errno = EINVAL;
    return -1;
  }

  if (clock_gettime(CLOCK_MONOTONIC, &start) < 0) return -1;

  while (true)
  {
    if (mps_linux_gpio_read_ready(gpio, &ready) < 0) return -1;
    if (ready == expected) return 0;

    if (clock_gettime(CLOCK_MONOTONIC, &now) < 0) return -1;
    elapsed_ns = ((int64_t)now.tv_sec - start.tv_sec) * 1000000000 + now.tv_nsec - start.tv_nsec;
    if (elapsed_ns >= (int64_t)timeout_ms * 1000000)
    {
      errno = ETIMEDOUT;
      return -1;
    }

    //被信号打断时重新检查电平和超时，其他休眠错误直接返回。
    if (nanosleep(&interval, NULL) < 0 && errno != EINTR) return -1;
  }
}

//仅由SPI线程调用；在提供时钟前清除旧通知，并确认本阶段DMA已经就绪。
int mps_linux_gpio_prepare_ready_fall(mps_linux_gpio_t *gpio)
{
  bool ready; //读取当前电平，同时清除该value描述符上已有的通知

  if (mps_linux_gpio_read_ready(gpio, &ready) < 0) return -1;
  if (!ready)
  {
    errno = EBUSY;
    return -1;
  }

  return 0;
}

//只在本阶段SPI交换后调用；下降沿事件可以早于poll，不依赖仍能读到低电平。
int mps_linux_gpio_wait_ready_fall(mps_linux_gpio_t *gpio, uint32_t timeout_ms)
{
  struct pollfd event;    //READY文件、关注的事件和内核写回的实际事件
  struct timespec start; //开始等待的单调时钟时间
  struct timespec now;   //本轮检查时间
  int64_t elapsed_ns;    //已经等待的纳秒数
  int remaining_ms;      //信号打断后使用剩余超时，不重新计时
  int result;            //poll返回结果
  bool ready;            //读取当前电平以清除本次事件，不要求电平仍为低

  if (gpio == NULL || gpio->ready_fd < 0 || timeout_ms > (uint32_t)INT_MAX)
  {
    errno = EINVAL;
    return -1;
  }

  event.fd = gpio->ready_fd;
  event.events = POLLPRI | POLLERR;
  event.revents = 0;

  if (clock_gettime(CLOCK_MONOTONIC, &start) < 0) return -1;

  while (true)
  {
    if (clock_gettime(CLOCK_MONOTONIC, &now) < 0) return -1;

    elapsed_ns = ((int64_t)now.tv_sec - start.tv_sec) * 1000000000
               + now.tv_nsec - start.tv_nsec;
    if (elapsed_ns >= (int64_t)timeout_ms * 1000000)
    {
      remaining_ms = 0;
    }
    else
    {
      remaining_ms = (int)timeout_ms - (int)(elapsed_ns / 1000000);
    }

    event.revents = 0;
    result = poll(&event, 1, remaining_ms);
    if (result < 0)
    {
      if (errno == EINTR) continue;
      return -1;
    }
    if (result == 0)
    {
      errno = ETIMEDOUT;
      return -1;
    }
    if ((event.revents & (POLLNVAL | POLLHUP)) != 0)
    {
      errno = EIO;
      return -1;
    }
    if ((event.revents & (POLLPRI | POLLERR)) != 0)
    {
      //内核通知已证明下降沿发生过；读value仅用于清除通知。
      if (mps_linux_gpio_read_ready(gpio, &ready) < 0) return -1;
      return 0;
    }

    errno = EIO;
    return -1;
  }
}

//关闭GPIO文件并恢复未打开状态。
void mps_linux_gpio_close(mps_linux_gpio_t *gpio)
{
  if (gpio == NULL) return;

  if (gpio->ready_fd >= 0) close(gpio->ready_fd);
  if (gpio->claim_fd >= 0) close(gpio->claim_fd);

  gpio->ready_fd = -1;
  gpio->claim_fd = -1;
}
