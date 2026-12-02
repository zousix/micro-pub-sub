# Phase 3 板级基准与故障恢复验收记录

本文件记录 Phase 3 的可复现基准数据：SPI 逐级提频、吞吐与延迟，以及异常退出和单端复位的恢复验证。所有数字均来自真实硬件实测，命令与结果一一对应。

## 1. 环境与工具链

```text
STM32      : STM32F407VET6 DevEBox, ST-LINK/V2 (V2J37S7, 0483:3748), 目标电压约3.24 V
Linux SoC  : 正点原子 i.MX6ULL ALPHA, armv7l, 内核4.1.15, SSH别名 imx6ull
接线       : SPI2 <-> ECSPI3; STM32 PB0(READY)->GP8, PB1(CLAIM)<-GP9
STM32工具链: CubeIDE自带 GCC 14.3.rel1
Linux工具链: arm-linux-gnueabihf-gcc 4.9.4 (Linaro)
```

命令行烧录与调试使用 CubeIDE 自带的 OpenOCD（不依赖图形界面）：

```text
OpenOCD  0.12.0+dev-00645-g2306f32ee (ST官方分支)
二进制   /opt/st/stm32cubeide_2.1.1/plugins/
         com.st.stm32cube.ide.mcu.externaltools.openocd.linux64_2.4.400.202601091506/tools/bin/openocd
脚本目录 /opt/st/stm32cubeide_2.1.1/plugins/
         com.st.stm32cube.ide.mcu.debug.openocd_2.3.300.202602021527/resources/openocd/st_scripts
```

注意：接口配置必须使用 `interface/stlink-dap.cfg`（新的 `adapter driver st-link`）。
`interface/stlink.cfg` 走已废弃的 `adapter driver hla` 路径，在该 OpenOCD 版本会卡在 `hla newtap`。

烧录：

```bash
openocd -s "$ST" -f interface/stlink-dap.cfg -f target/stm32f4x.cfg \
  -c "program micro_stm32/Debug/micro_stm32.elf verify reset exit"
```

实测结果：`Programming Finished` / `Verified OK` / `Resetting Target`；芯片 `device id = 0x10076413`，Flash 512 KiB。

## 2. SPI 逐级提频、吞吐与延迟

### 2.1 测量方法

工具：`platform/linux_spi_test/spi_speed_test.c`（构建目标 `linux_spi_speed_test`）。

```text
用法: linux_spi_speed_test <speed_hz> [iterations]
```

- 阶段1 纯链路头事务：双方均不声明 `HAS_DATA`，只交换24字节链路头，测量包含GPIO握手的完整往返延迟；
- 阶段2 最大业务帧：267字节 Best Effort 帧（Topic `ota/data`，Payload 256字节），测量事务延迟和有效Payload吞吐；
- 计时使用 `CLOCK_MONOTONIC`，只包住 `mps_linux_transport_exchange()` 调用；
- 事务之间固定等待5 ms，让STM32从 `WAIT_CLAIM_RELEASE` 回到 `IDLE`，该间隔不计入延迟；
- 单次超时不终止测试，计数后等待200 ms再继续，连续5次失败才放弃该阶段。

SPI Slave 的时钟由 Master 提供，因此提频只改 Linux 侧 `speed_hz`，STM32 固件不需要修改。

### 2.2 实测数据

i.MX6ULL 实测，每档 50 次迭代、2 个阶段，全部 0 失败：

| 请求时钟 | 链路头均值 | 链路头 P99 | 最大帧均值 | 最大帧 P99 | 有效Payload吞吐 |
|---|---|---|---|---|---|
| 100 kHz | 4428 us | 4452 us | 41035 us | 41300 us | 6.09 KiB/s |
| 250 kHz | 2399 us | 2410 us | 17564 us | 17647 us | 14.23 KiB/s |
| 500 kHz | 1816 us | 1832 us | 10597 us | 10657 us | 23.59 KiB/s |
| 750 kHz | 1620 us | 1637 us | 8151 us | 8317 us | 30.67 KiB/s |
| 1 MHz | 1525 us | 1643 us | 6931 us | 7188 us | 36.07 KiB/s |
| 1.5 MHz | 1429 us | 1445 us | 5947 us | 6251 us | 42.04 KiB/s |
| 2 MHz | 1382 us | 1395 us | 5230 us | 7327 us | 47.80 KiB/s |
| 4 MHz | 1321 us | 1342 us | 4066 us | 4500 us | 61.49 KiB/s |
| 8 MHz | 1291 us | 1293 us | 3921 us | 4195 us | 63.75 KiB/s |

复现：

```bash
cmake -S platform/linux_spi_test -B build-linux-spi-arm \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchains/arm-linux-gnueabihf.cmake" \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux-spi-arm --target linux_spi_speed_test
scp build-linux-spi-arm/linux_spi_speed_test imx6ull:/tmp/
ssh imx6ull 'chmod +x /tmp/linux_spi_speed_test'
for s in 100000 250000 500000 750000 1000000 1500000 2000000 4000000 8000000; do
  ssh imx6ull "/tmp/linux_spi_speed_test $s 50"
done
```

### 2.3 结论

- 吞吐随提频单调上升，但从 4 MHz 到 8 MHz 只从 61.49 升到 63.75 KiB/s（+3.7%），已经明显饱和；
- 纯链路头事务延迟在 1 MHz 以上稳定在约 1.3 ms，不再随 SPI 时钟继续下降；
- 因此约 2 MHz 以上，链路是**握手与轮询延迟瓶颈**，不是 SPI 时钟瓶颈：
  - `mps_linux_gpio_wait_ready()` 按约 1 ms 粒度轮询，每笔事务包含约 4 次等待；
  - STM32 `prepare_payload()` 为阶段边界固定保持 READY 低约 2 ms。
- 有效吞吐只统计 Payload 字节，不含链路头、Padding 和 GPIO 握手时间；
- 请求时钟与实际时钟不是线性关系（ECSPI 分频器取整），因此表中给出的都是"请求值 + 实测延迟"，不宣称等于实际 SCK。

### 2.4 STM32 侧状态证据

扫描结束后通过 ST-Link 读取 `spi_transport` 运行内存：

```text
state         = MPS_TRANSPORT_IDLE
header_count  = 1008     （9档 × (10预热 + 50链路头 + 50最大帧) = 990 加上余量）
error_count   = 0
retry_count   = 0
```

900 次测量事务零错误，STM32 回到空闲态。

## 3. Linux 进程在 CLAIM=1 时被强杀后的恢复

### 3.1 发现的缺陷

Linux 进程在 CLAIM=1 时异常退出时，sysfs 的 GPIO 输出电平会**保留**（状态在内核侧，不随进程文件描述符关闭而复位）。此时：

- STM32 的阶段超时会把链路推进到 `RECOVERY`；
- `recover()` 中 `if (claim_state == GPIO_PIN_SET) return;` 会一直等待 CLAIM 释放；
- 新进程的 `mps_linux_transport_handshake()` 原本是"先拉高 CLAIM 再等 READY"，没有下降沿，
  于是 STM32 永远不拉高 READY，握手永久超时，链路死锁，只能手动拉低 CLAIM 或复位 STM32。

### 3.2 修复

修改 `linux/src/mps_linux_transport.c` 的 `mps_linux_transport_handshake()`：
在声明新会话之前，先拉低 CLAIM 并等待 10 ms，让仍处于 `RECOVERY` 的 STM32 回到 `IDLE`，
再拉高 CLAIM 发起新会话。正常场景下 CLAIM 本来就是低电平，该操作为无害的幂等动作。

### 3.3 验证

工具：`platform/linux_spi_test/kill_recovery_test.c`（构建目标 `linux_kill_recovery_test`）。

```text
wedge  : 建立会话 -> 拉高CLAIM -> 等READY -> raise(SIGKILL)，不做任何清理
verify : 重新握手并完成一次Reliable收发闭环
```

实测：

```text
wedge : WEDGE session_id=379612603 CLAIM=1 READY=1, killing process with SIGKILL
        进程 exit_code=137 (SIGKILL)
        ST-Link读取: state=MPS_TRANSPORT_RECOVERY, error_count=1, recovery_hardware_ready=true
verify: Handshake: session_id=1750941701
        PASS kill recovery: CLAIM released, new session, Reliable ACK closed
        ST-Link读取: state=MPS_TRANSPORT_IDLE, session_id=1750941701,
                     recovery_hardware_ready=false, retry_count=0
```

复现：

```bash
ssh imx6ull '/tmp/linux_kill_recovery_test wedge'   # 期望 exit 137
ssh imx6ull '/tmp/linux_kill_recovery_test verify'  # 期望 PASS
```

## 4. STM32 硬复位拒绝旧 session 的自动化验证

### 4.1 自动化流程

关键点是复位使用 `reset run`（复位后立即运行），而不是 `reset halt`，避免把核心留在暂停态而产生干扰。

1. 板上后台启动 `linux_stm32_restart_test`，输出重定向到 `/tmp/restart_out.txt`；
2. 主机轮询该文件，等待出现 `READY_FOR_STM32_RESET`；
3. 主机执行 `openocd ... -c "init; reset run; exit"`；
4. 测试等待窗口结束后读取结果。

测试的复位等待窗口已从 3 s 放宽到 8 s，为外部自动化流出时间。

### 4.2 实测结果

```text
READY_FOR_STM32_RESET old_session_id=349283035
PASS STM32 restart: old_session=349283035 rejected, new_session=2374203427 Reliable recovered
```

即：复位后 Linux 用旧 session_id 发起的事务被拒绝，Linux 重新握手获得新 session_id，并重新完成 Reliable ACK 闭环。

复现：

```bash
ssh imx6ull 'rm -f /tmp/restart_out.txt; nohup /tmp/linux_stm32_restart_test > /tmp/restart_out.txt 2>&1 &'
# 轮询等到 READY_FOR_STM32_RESET 后：
openocd -s "$ST" -f interface/stlink-dap.cfg -f target/stm32f4x.cfg -c "init; reset run; exit"
ssh imx6ull 'cat /tmp/restart_out.txt'
```

## 5. 构建状态

```text
STM32 CubeIDE GCC 14.3      : 构建通过, text=17552 data=12 bss=2804
Linux ARM 严格交叉编译       : 全部目标通过 (-Wall -Wextra -Wpedantic -Werror)
PC CTest                    : 10/10 通过
```

## 6. 本阶段未覆盖

- 10,000 帧压力测试：用户明确排除，不做；
- STM32 -> Linux反向Reliable已通过独立临时发送入口实机验收；当前正式固件不自动产生业务帧，
  如需重复该板级用例，需要再次临时装载测试帧；
- 提频瓶颈优化（减小轮询粒度、取消固定 2 ms 阶段间隔）尚未实施；
- 逻辑分析仪波形仍未采集。
