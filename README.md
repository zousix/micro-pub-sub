# Micro-PubSub

面向STM32F407与i.MX6ULL/Linux的轻量级嵌入式发布订阅中间件，公共C协议模块通过SPI/GPIO可靠链路连接两端业务。

当前已完成P4 FreeRTOS业务闭环，并于2026-11-11跑通P5真实A/B OTA：Linux发送bin，STM32接收、校验并保存启动记录，重启后App B完成健康确认，Linux正常退出0。当前板上运行App B版本3。使用与边界见 [P5 OTA说明](docs/p5_ota.md)，本次证据见 [P5验证记录](docs/p5_validation_2026-11-11.md)。

## 当前学习目标

1. 理解 CRC 只能检测传输中的意外损坏，不能提供安全认证。
2. 学会用已知测试向量验证协议基础模块。
3. 保持公共逻辑不依赖 HAL、FreeRTOS 或 Linux API，使同一份代码能够在 PC、MCU 和 SoC 上复用。

## 构建和测试

安装 CMake 后：

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

Phase 1历史PC全量测试为 `10/10` 通过，ASan/UBSan通过，核心行覆盖率99.09%。P5本次完成Linux本机/ARM交叉编译、STM32 App A/B与Bootloader构建、软件模拟和真实OTA验证；没有重跑全量CTest，也未完成断电注入或长时间压力验收。不同阶段的证据不可混用。

## 正式Linux程序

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

版本和编号是示例值，须对应实际待升级固件和新的会话。当前板上已经确认B版本3，不能直接重放这个命令；下一次需发送按A地址链接、版本高于3的固件。发送端自动计算文件大小和CRC32，逐块等写入确认，end后等Success，再完成最后ACK并退出。详细步骤见 [P5 OTA说明](docs/p5_ota.md)。

## Phase 0 文档

- `docs/topic_catalog.md`：Topic、方向、QoS、Retain和Payload；
- `docs/business_frame.md`：业务帧和CRC；
- `docs/link_header.md`：SPI链路头和两阶段交换；
- `docs/reliability.md`：ACK、重传、去重、超时和恢复；
- `docs/link_state_machine.md`：STM32 Transport状态机；
- `docs/error_codes.md`：模块和错误码；
- `docs/task_threads.md`：系统分层和双端任务/线程；
- `docs/message_ownership.md`：句柄、引用计数和生命周期；
- `docs/memory_budget.md`：STM32静态RAM初始预算；
- `docs/phase0_checklist.md`：Phase 0关闭条件。
- `docs/phase2_bringup.md`：Phase 2板级参数、实施顺序和验收记录。

## 双端最小交叉编译

STM32F407和i.MX6ULL最小工程位于 `platform/`，详细命令见：

```text
platform/README.md
```

交叉编译成功不等于目标板运行成功，Phase 0验收仍要求在真实目标上执行最小产物。

## 实施顺序

```text
CRC
-> 业务帧显式编解码
-> 序号、确认和去重
-> 静态内存池
-> Topic、QoS、Retain
-> PC 端链路回环
-> STM32/Linux 板级通信
-> FreeRTOS Pub/Sub 闭环
-> Bootloader 与 A/B OTA
-> 压力测试和性能量化
```

实现、构建、测试与烧录按本轮授权推进；验证结论应区分纯逻辑、软件模拟和真实硬件。10,000帧压力测试仍按用户要求排除。
