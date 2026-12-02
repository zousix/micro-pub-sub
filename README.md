# Micro-PubSub

Micro-PubSub 是一套面向 i.MX6ULL（Linux）和 STM32F407（FreeRTOS）的板间发布订阅中间件。两块板通过 SPI 交换控制命令、设备状态、温度和日志，Linux 也可通过这条链路升级 STM32 固件。

业务按 Topic 收发消息，SPI 握手、校验和重传由传输层处理。以 LED 控制为例，Linux 发布 `control/led`，STM32 执行后通过 `state/led` 回传实际状态。

```text
i.MX6ULL / Linux           SPI 全双工 + GPIO 握手         STM32F407 / FreeRTOS
发布控制命令、发送固件           ─────────────────→      执行控制、写入 Flash
订阅状态、温度和日志             ←─────────────────      发布状态、温度和日志
```

## 实现

- SPI 先交换链路头，再按长度交换业务帧。每个阶段由 STM32 配好 DMA 并拉高 READY，Linux 收到就绪信号后提供时钟。[SPI 握手](docs/link_header.md)
- Router 按 Topic 分发消息，并根据 QoS 选择队列。任务间通过句柄传递固定块内存池中的消息，引用计数归零后回收，代数用于识别失效句柄。[Topic 表](docs/topic_catalog.md) / [消息池](docs/message_ownership.md)
- 传输层用 CRC 校验帧，靠序号匹配 ACK。可靠消息等不到 ACK 时使用原序号重发，接收端对重复帧只补发 ACK。[重传和去重](docs/reliability.md)
- 升级时，Linux 发一块固件，等 STM32 确认写入进度再发下一块。STM32 把镜像写到另一槽，校验通过后记录待启动版本。重启后 Bootloader 先启动候选槽，新应用完成基本启动检查后写入确认。[A/B OTA](docs/p5_ota.md)

## 实机验证

双板连续运行约 5 分钟。Linux 完成 LED 控制，收到 1 条 LED 状态和 301 条温度消息。[双板运行记录](docs/p4_validation_2026-10-07.md#最终正式版本运行)

实机完成一次 A/B 升级，从 A 槽版本 2 切到 B 槽版本 3。重启后 B 槽应用完成启动确认，Linux 发送程序正常退出。[升级记录](docs/p5_validation_2026-11-11.md)

## 代码入口

| 路径 | 内容 |
| --- | --- |
| [`src/`](src) · [`include/`](include) | C11 公共模块，包括帧编解码、消息池、队列和 OTA 协议 |
| [`linux/`](linux) · [`platform/linux_spi_test/main.c`](platform/linux_spi_test/main.c) | Linux 线程和传输适配、命令和固件发送入口 |
| [`micro_stm32/`](micro_stm32) | STM32CubeIDE 工程、FreeRTOS 任务及 SPI/DMA 适配 |
| [`bootloader/`](bootloader) | STM32 A/B 启动选择与试运行处理 |
| [`tests/`](tests) | PC 端协议和数据结构测试 |

## 构建和测试

PC 上装好 CMake 和 GCC 就能跑这部分测试，不用接板。

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

Phase 1 跑过 10 项 PC 测试，全部通过。该阶段的 ASan 和 UBSan 检查也通过，核心模块行覆盖率为 99.09%。

## Linux 上板与运行

从仓库根目录交叉编译。

```sh
cmake -S platform/linux_spi_test -B build-linux-spi-arm \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchains/arm-linux-gnueabihf.cmake" \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux-spi-arm --target mps_linux_app --parallel
```

STM32 先烧好本仓库的应用固件，再把 Linux 程序拷到 i.MX6ULL 上运行。[接线和板级配置](docs/phase3_benchmark.md)

```sh
scp build-linux-spi-arm/mps_linux_app imx6ull:/tmp/mps_linux_app
ssh imx6ull
chmod +x /tmp/mps_linux_app
/tmp/mps_linux_app
```

不带参数启动会发一条开灯命令，随后接收 LED 状态、温度和日志。按 Ctrl+C 退出。

### 发固件

```sh
/tmp/mps_linux_app --ota /tmp/app_b.bin 3 2026111103
```

命令以 B 槽镜像为例。镜像需按非运行槽的地址链接，版本需高于已确认版本，每次升级使用新编号。[镜像怎么编译和发送](docs/p5_ota.md)

## 设计文档

- [系统分层与任务分工](docs/task_threads.md) · [STM32 传输状态机](docs/link_state_machine.md)
- [业务帧和 CRC](docs/business_frame.md) · [错误码](docs/error_codes.md) · [静态 RAM 预算](docs/memory_budget.md)
- [上板配置](docs/phase2_bringup.md) · [板级测试记录](docs/phase3_benchmark.md) · [双端最小交叉编译](platform/README.md)
