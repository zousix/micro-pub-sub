# Phase 2 板级 SPI/DMA/GPIO Bring-up

## 1. 阶段目标

Phase 2 只验证板级基础链路，不接入 Router、FreeRTOS 业务任务、ACK、重传或 OTA。

首个闭环是：

```text
Linux SPI Master 发送固定长度测试模式
-> STM32 SPI Slave 先准备 DMA
-> STM32 拉起 READY
-> Linux 拉起 CLAIM 并通过 NSS 启动 SPI 传输
-> DMA 完成后 STM32 释放 READY
-> 两端比对固定测试字节
```

## 2. 当前基线（2026-08-17）

- PC 纯逻辑测试 `10/10` 通过；
- STM32 最小工程可由 `arm-none-eabi-gcc` 构建；
- Linux ARM 最小工程可由 `arm-linux-gnueabihf-gcc` 构建；
- STM32 基线产物为 ARM EABI5 ELF，`text=144, data=0, bss=0`；
- Linux 基线产物为 ARM hard-float ELF，动态加载器为 `/lib/ld-linux-armhf.so.3`；
- 当前未检测到 ST-Link、USB 串口、逻辑分析仪或 `/dev/spidev*`；
- STM32 芯片已选定 STM32F407VET6，链接脚本按 512 KiB Flash 限制；
- Linux 目标已选定正点原子 ALPHA i.MX6ULL eMMC 版，拟采用 ECSPI3；
- 两块实物尚未到手，底板版本、引脚和电气时序仍须在实物与原理图对照后冻结；
- STM32 Bring-up 驱动栈选择 HAL。

## 3. 必须先冻结的板级参数

| 项目 | STM32 | Linux SoC |
|---|---|---|
| 开发板/芯片完整型号 | STM32F407VET6，底板 TBD | 正点原子 ALPHA i.MX6ULL eMMC，底板版本待实物确认 |
| SPI 外设/设备节点 | TBD | ECSPI3 候选，`/dev/spidevX.Y` 待设备树和实机确认 |
| SCK | TBD | TBD |
| MOSI | TBD | TBD |
| MISO | TBD | TBD |
| NSS | TBD，硬件输入 | TBD，Master 输出 |
| READY | TBD，输出 | TBD，输入/事件 |
| CLAIM | TBD，输入 | TBD，输出 |
| DATA_PENDING | TBD，输入 | TBD，输出 |
| UART TX/RX | TBD | TBD/不适用 |
| SPI mode | mode 0 候选，待两端确认 | mode 0 候选，待两端确认 |
| 首轮 SPI 时钟 | 由 Master 提供 | 100 kHz 候选 |

引脚表没有冻结前，不编写寄存器或 HAL 初始化代码，避免将错误的复用功能、DMA Stream/Channel 或电平关系固化进工程。

## 4. 实施顺序

1. 确认开发板原理图、3.3 V 电平、共地和引脚复用关系。
2. 建立 STM32 时钟、UART 和可烧录的 LED/heartbeat 基线。
3. 建立 SPI Slave 固定 32 字节 DMA 收发，暂不加链路头。
4. Linux 端使用 `spidev` 以 mode 0、8 bit/word、100 kHz 发送递增测试模式。
5. 加入 READY 和 CLAIM，验证“先准备 DMA，再 READY，后 SPI 时钟”。
6. 加入 DATA_PENDING；`INT` 名称不再另造一根线，按已冻结协议使用 READY/REQ 表示 STM32 请求事务。
7. 将固定模式替换为 24 字节链路头，仅验证编解码和头 CRC。
8. 采集逻辑分析仪波形并记录固件 Git SHA、引脚、SPI 参数、测试次数和结果。

## 5. 首轮固定测试模式

32 字节事务使用：

```text
Linux TX: 00 01 02 ... 1F
STM32 TX: A0 A1 A2 ... BF
```

两端每次事务都必须完整收到对端的 32 字节；任何字节不同都记为失败，不得只判断 DMA 完成标志。

## 6. 验收记录模板

```text
date/time:
git_sha:
stm32_board:
linux_board:
firmware/tool versions:
pin_map:
spi_mode / speed / bits_per_word:
transaction_length:
transaction_count:
byte_mismatch_count:
timeout_count:
reset_idle_levels:
logic_analyzer_capture:
result:
notes:
```

## 7. Phase 2 关闭条件

- [ ] 单向固定长度 SPI DMA 通信稳定；
- [ ] STM32 和 Linux 任一端复位后，NSS/READY/CLAIM/DATA_PENDING 回到安全空闲电平；
- [ ] 超时路径能释放握手线，不留下永久忙状态；
- [ ] 24 字节链路头可稳定交换并通过 CRC 校验；
- [ ] 逻辑分析仪证明 DMA-ready、READY、CLAIM/NSS 和 SPI clock 时序符合设计；
- [ ] 测试记录可由他人按固件版本和命令复现。
