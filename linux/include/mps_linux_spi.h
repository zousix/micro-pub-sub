#ifndef MPS_LINUX_SPI_H
#define MPS_LINUX_SPI_H

#include <stdint.h>

typedef struct
{
  int fd;                //spidev文件描述符，-1表示未打开
  uint32_t speed_hz;     //本链路SPI时钟频率
  uint8_t mode;          //SPI mode 0～3
  uint8_t bits_per_word; //每个SPI数据单元的位数
} mps_linux_spi_t;       //Linux spidev设备运行上下文

//打开并配置spidev；成功返回0，失败返回-1并保留errno。
//仅用于首次打开或关闭后重开；已有打开的设备必须先关闭。
int mps_linux_spi_open(mps_linux_spi_t *spi, const char *device, uint32_t speed_hz, uint8_t mode);

//关闭spidev并把fd恢复为-1；允许重复调用。
void mps_linux_spi_close(mps_linux_spi_t *spi);

//执行一次指定长度的SPI全双工交换；成功返回0，失败返回-1。
int mps_linux_spi_transfer(mps_linux_spi_t *spi, const uint8_t *tx_bytes, uint8_t *rx_bytes, uint16_t length);

#endif
