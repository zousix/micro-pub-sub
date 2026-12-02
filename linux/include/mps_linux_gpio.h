#ifndef MPS_LINUX_GPIO_H
#define MPS_LINUX_GPIO_H

#include <stdbool.h>
#include <stdint.h>

typedef struct
{
  int ready_fd; //READY输入的sysfs value文件描述符
  int claim_fd; //CLAIM输出的sysfs value文件描述符
} mps_linux_gpio_t;

//配置READY下降沿事件和CLAIM，并保持value文件打开；成功返回0，失败返回-1。
int mps_linux_gpio_open(mps_linux_gpio_t *gpio, uint32_t ready_number, uint32_t claim_number);

//读取STM32的READY电平；成功返回0，失败返回-1。
int mps_linux_gpio_read_ready(mps_linux_gpio_t *gpio, bool *ready);

//设置Linux的CLAIM电平；成功返回0，失败返回-1。
int mps_linux_gpio_write_claim(mps_linux_gpio_t *gpio, bool claim);

//等待READY达到指定电平；超时或访问失败返回-1。
int mps_linux_gpio_wait_ready(mps_linux_gpio_t *gpio, bool expected, uint32_t timeout_ms);

//仅由SPI线程调用：SPI前读取READY并清旧通知；当前不是高电平时返回EBUSY。
int mps_linux_gpio_prepare_ready_fall(mps_linux_gpio_t *gpio);

//SPI后等待本阶段下降沿并清通知；中间禁止其他调用读取同一ready_fd。
//当前电平可能已再次为高，仍返回成功；超时返回ETIMEDOUT，timeout_ms不超过INT_MAX。
int mps_linux_gpio_wait_ready_fall(mps_linux_gpio_t *gpio, uint32_t timeout_ms);

//关闭READY和CLAIM文件，并把文件描述符恢复为-1。
void mps_linux_gpio_close(mps_linux_gpio_t *gpio);

#endif
