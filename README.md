# Micro-PubSub

**连接 Linux 应用和 STM32 实时任务的轻量级发布订阅中间件。** 项目运行在 i.MX6ULL（Linux）和 STM32F407（FreeRTOS）上，用一条 SPI 链路支持控制下发、状态回传、温度和日志上报，以及 STM32 固件升级。

## 项目解决的问题

双板系统里，控制、采集和升级都要共享同一条通信链路。Micro-PubSub 给业务提供统一的 Topic 发布与订阅接口。以 LED 控制为例，Linux 发布 `control/led`，STM32 执行后发布 `state/led`。温度和日志业务也走同一套路由和传输接口，SPI、DMA 和 GPIO 握手由传输层管理。

```text
i.MX6ULL / Linux           SPI 全双工 + GPIO 握手         STM32F407 / FreeRTOS
发布控制命令、发送固件           ─────────────────→      执行控制、写入 Flash
订阅状态、温度和日志             ←─────────────────      发布状态、温度和日志
```

## 核心设计

- **消息路由与资源管理**　按 Topic 分发，通过 QoS 队列区分可靠消息与尽力而为消息。使用固定块内存池、带代数的句柄和引用计数管理消息，任务间通过队列移交句柄。[Topic 目录](docs/topic_catalog.md) · [消息生命周期](docs/message_ownership.md)
- **SPI 两阶段握手**　Linux 作为主机先交换链路头，再按长度交换业务帧。STM32 每一阶段都在准备好 DMA 收发后通过 GPIO 通知 Linux，由 Linux 提供 SPI 时钟。[链路头与两阶段交换](docs/link_header.md)
- **可靠传输**　用 CRC 检测传输损坏，用序号和 ACK 匹配确认，超时后以同一序号重传。接收端识别重复帧后重新确认，避免重复投递给业务任务。[确认、重传与去重](docs/reliability.md)
- **A/B 固件升级**　Linux 分块发送固件，收到写入进度确认后继续发送。STM32 将固件写入非运行槽并进行整包校验，再提交待试运行记录。重启后由 Bootloader 选择候选槽，新应用完成基本启动检查后确认该版本。[升级流程和使用说明](docs/p5_ota.md)

## 实机验证

- **控制与遥测**　正式程序在双板上运行约 5 分钟，完成 LED 控制与状态回传，收到 301 条温度消息。[双板业务验证记录](docs/p4_validation_2026-10-07.md#最终正式版本运行)
- **固件升级**　i.MX6ULL 向 STM32 发送固件，实机从 A 槽版本 2 升级到 B 槽版本 3。重启后新应用完成基本启动确认，Linux 发送程序以退出码 0 结束。[A/B OTA 验证记录](docs/p5_validation_2026-11-11.md)

## 代码入口

| 路径 | 内容 |
| --- | --- |
| [`src/`](src) · [`include/`](include) | C11 公共模块，包括帧编解码、消息池、队列和 OTA 协议 |
| [`linux/`](linux) · [`platform/linux_spi_test/main.c`](platform/linux_spi_test/main.c) | Linux 线程和传输适配、命令和固件发送入口 |
| [`micro_stm32/`](micro_stm32) | STM32CubeIDE 工程、FreeRTOS 任务及 SPI/DMA 适配 |
| [`bootloader/`](bootloader) | STM32 A/B 启动选择与试运行处理 |
| [`tests/`](tests) | PC 端协议和数据结构测试 |

## 构建和测试

在安装 CMake 和 GCC 的环境中，从仓库根目录运行。PC 测试无需连接开发板。

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

Phase 1 的历史 PC 测试为 `10/10` 通过，ASan/UBSan 通过，核心行覆盖率为 99.09%。P5 实机升级另有独立验证记录，列出了交叉编译、软件模拟和实机结果及覆盖范围。

## Linux 上板与运行

在项目根目录交叉编译：

```sh
cmake -S platform/linux_spi_test -B build-linux-spi-arm \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchains/arm-linux-gnueabihf.cmake" \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux-spi-arm --target mps_linux_app --parallel
```

ARM产物为 `build-linux-spi-arm/mps_linux_app`。板级联调和测试配置见 [Phase 3 板级记录](docs/phase3_benchmark.md)。STM32须运行当前Router固件。部署运行：

```sh
scp build-linux-spi-arm/mps_linux_app imx6ull:/tmp/mps_linux_app
ssh imx6ull
chmod +x /tmp/mps_linux_app
/tmp/mps_linux_app
```

不带参数时，Application发布开灯命令并接收LED、温度和日志；Ctrl+C结束程序，main也会检测工作线程异常并清理。

OTA启动格式：

```sh
/tmp/mps_linux_app --ota /tmp/app_b.bin 3 2026111103
```

版本和编号是示例值，须对应实际待升级固件和新的会话。若目标板已确认 B 槽版本 3，下一次升级应选择按 A 槽地址链接且版本更高的固件。发送端自动计算文件大小和CRC32，逐块等写入确认，end后等Success，再完成最后ACK并退出。详细步骤见 [P5 OTA说明](docs/p5_ota.md)。

## 设计文档

- [系统分层与任务分工](docs/task_threads.md) · [STM32 传输状态机](docs/link_state_machine.md)
- [业务帧和 CRC](docs/business_frame.md) · [错误码](docs/error_codes.md) · [静态 RAM 预算](docs/memory_budget.md)
- [上板配置](docs/phase2_bringup.md) · [板级测试记录](docs/phase3_benchmark.md) · [双端最小交叉编译](platform/README.md)
