#include "mps_linux_spi.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/spi/spidev.h>
#include <stddef.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

//打开并配置Linux SPI Master设备。
int mps_linux_spi_open(mps_linux_spi_t *spi, const char *device, uint32_t speed_hz, uint8_t mode)
{
  int fd;                    //打开的设备描述符
  uint8_t bits_per_word = 8; //每个SPI数据单元固定8位

  //访问上下文和打开设备前，先拒绝无效参数。
  if (spi == NULL || device == NULL || speed_hz == 0 || mode > SPI_MODE_3)
  {
    errno = EINVAL;
    return -1;
  }

  spi->fd = -1;
  fd = open(device, O_RDWR);
  if (fd < 0) return -1;

  //任意配置失败都关闭设备，并保留原来的错误原因。
  if (ioctl(fd, SPI_IOC_WR_MODE, &mode) < 0 ||
      ioctl(fd, SPI_IOC_WR_BITS_PER_WORD, &bits_per_word) < 0 ||
      ioctl(fd, SPI_IOC_WR_MAX_SPEED_HZ, &speed_hz) < 0)
  {
    int saved_errno = errno; //配置失败原因
    close(fd);
    errno = saved_errno;
    return -1;
  }

  //全部配置成功后保存，供后续收发使用。
  spi->fd = fd;
  spi->speed_hz = speed_hz;
  spi->mode = mode;
  spi->bits_per_word = bits_per_word;
  return 0;
}

//使用spidev执行一次SPI全双工字节交换。
int mps_linux_spi_transfer(mps_linux_spi_t *spi, const uint8_t *tx_bytes, uint8_t *rx_bytes, uint16_t length)
{
  struct spi_ioc_transfer transfer = {0}; //本次SPI交换参数，未使用字段保持为0
  int result;                             //本次SPI实际交换的字节数

  if (spi == NULL || spi->fd < 0 || tx_bytes == NULL || rx_bytes == NULL || length == 0)
  {
    errno = EINVAL;
    return -1;
  }

  transfer.tx_buf = (uintptr_t)tx_bytes;
  transfer.rx_buf = (uintptr_t)rx_bytes;
  transfer.len = length;
  transfer.speed_hz = spi->speed_hz;
  transfer.bits_per_word = spi->bits_per_word;

  result = ioctl(spi->fd, SPI_IOC_MESSAGE(1), &transfer);
  if (result < 0) return -1;

  if (result != length)
  {
    errno = EIO;
    return -1;
  }

  return 0;
}

//关闭Linux SPI Master设备。
void mps_linux_spi_close(mps_linux_spi_t *spi)
{
  if (spi == NULL) return;

  if (spi->fd >= 0) close(spi->fd);
  spi->fd = -1;
}
