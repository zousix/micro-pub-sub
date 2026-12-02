# P4 验证记录（2026-10-07）

本轮范围：Retain 新会话回放、Linux 工作线程异常退出、约 5 分钟正常运行及资源数据整理。不进行 10,000 帧压力测试，不更新项目交接记录。

## 构建

- Linux 主机及 ARM 交叉构建均成功，目标为 `mps_linux_app`。
- STM32 CubeIDE Debug 构建成功：0 errors、0 warnings。
- STM32 ELF SHA-256：`8a15ebd44a8c358669c5733d2547ec8a5bf794ed815b3dd75744839a5838fe5a`。
- Linux ARM 程序 SHA-256：`92d38c76999eb9e68a5b94ab1c6aa98345c96b48095c728704479e8956ac1287`。
- 本轮未新增或运行单元测试。`git diff --check` 未通过：已有改动包含行尾空白和 Cube 生成文件的 CRLF；未批量修改这些非目标格式。

## Linux 异常退出（已验证）

新 Linux 程序已上传至 i.MX6ULL `/tmp/mps_linux_app`。首次验证时 STM32 运行此前烧录的固件；连接 ST-LINK 后已烧录新正式固件，并追加异常清理验证。

先正常运行约 8 秒，收到 LED、温度、资源日志；请求 SIGTERM 后进程退出，CLAIM=0。外层 `timeout` 返回 124 表示到达测试时限，不能把它当作应用退出码。

故障验证时启动正式 Linux 程序，2 秒后临时把 GPIO8 的 `edge` 从 `falling` 改为 `none`，使 READY 下降沿通知中断。观察到：

```text
Transport exchange: Connection timed out
工作线程提前退出，停止程序并清理资源
FAULT_EXIT=1
CLAIM=0
```

程序自行退出，未等到外层 15 秒超时。测试结束后 GPIO8 的 `edge` 已恢复为 `falling`，无遗留 `mps_linux_app` 进程。该结果验证 SPI 工作线程错误触发主程序自动退出、退出码和 CLAIM 释放。

追加验证使用新正式 STM32 固件，Linux 临时诊断版本仅在正式 main 的队列回收后增加一次消息池占用打印，其他正式对象文件复用，未修改工作区生产源码。重复相同故障后得到 `CLEANUP_POOL_USED=0`、`FAULT_EXIT=1`、`CLAIM=0`，证明本次异常路径没有遗留池引用。该结果不表示所有故障类型均已覆盖。

原始日志：本机 `/tmp/mps-p4-linux-normal.log`、`/tmp/mps-p4-linux-fault.log`、`/tmp/mps-p4-cleanup-fault.log`。

## 新 STM32 固件的链接资源

以下是本轮新编译固件的数据，不能与板上旧固件的运行高水位混为一谈。

| 项目 | 字节 | 占容量 |
|---|---:|---:|
| Flash 有效段合计（text + data） | 44364 | 512 KiB 的 8.46% |
| 普通 SRAM 预留（data + bss，含主栈/堆预留） | 34096 | 128 KiB 的 26.01% |
| CCMRAM | 0 | 64 KiB 的 0% |
| `.data` | 96 | |
| `.bss` | 32460 | |
| `._user_heap_stack` | 1540 | |

5 个静态业务任务栈合计 6656 字节：Transport 2048、Router 1536、Control/Sensor/Log 各 1024。FreeRTOS 配置堆为 15360 字节，已包含于静态 SRAM 用量，不能重复相加。配置启用了动态分配支持，但当前 Idle、Timer 任务由 CMSIS 包装层提供静态栈和控制块，Timer 队列也使用静态创建分支。

目标 ELF 调试类型的 `sizeof`：消息池 4400 字节、Transport 976 字节、Router 280 字节、Sensor 12 字节，共享上下文合计 5668 字节；每个业务任务控制块 92 字节。这些对象均已计入 SRAM 总量。Transport 包含三份 267 字节 Payload 缓冲区（TX、RX、Padding）及两份 24 字节链路头，不能仅按两份 Payload 估算。DMA 缓冲区属于普通 SRAM 中的上下文，没有放入 CCMRAM。

证据：`micro_stm32/Debug/micro_stm32.elf`、`micro_stm32/Debug/micro_stm32.map`、本机 `/tmp/mps-p4-stm32-build.log`。

## 约 5 分钟运行（新 Linux + 板上现有 STM32 固件）

正式 Linux 程序运行约 300 秒后发送 SIGTERM，直接等待应用进程获得退出码，结果 `STEADY_EXIT=0`、`CLAIM=0`，GPIO8 保持 `falling`，无遗留进程。

- 收到 301 条温度、1 条 LED 状态，资源日志中有 302 份消息池样本。
- 未出现 Transport 握手或交换错误。
- 消息池采样占用范围 2～7 块，最后为 2 块；历史峰值 11 块。分配失败、retain 失败、release 失败全程均为 0。
- RX、Control、High、Medium 队列历史峰值均为 1，Low 队列历史峰值为 8；这些历史计数包含本轮开始前的运行。
- Low 丢弃计数由 25207 增至 25261；前 10 份队列样本之后均保持 25261。这表明启动积压期间丢弃 54 条日志，随后没有继续丢弃；不能声称整个窗口零丢弃。

| 任务 | 配置栈字节 | 本窗口最小剩余字节 | 对应最大已用字节 |
|---|---:|---:|---:|
| Transport | 2048 | 1816 | 232 |
| Router | 1536 | 1356 | 180 |
| Control | 1024 | 828 | 196 |
| Sensor | 1024 | 764 | 260 |
| Log | 1024 | 328 | 696 |

高水位是任务自启动以来的最小剩余量，本窗口读取的值可能包含此前更深的调用；这是板上现有固件的结果，尚未代表新回放固件。短时正常运行也不替代长时间或故障压力验收。

原始日志：本机 `/tmp/mps-p4-steady.log` 和 `/tmp/mps-p4-steady-result.log`。

## Retain 新会话回放（已验证）

ST-LINK 识别后，新正式固件烧录及 Flash 校验成功。另构建临时 STM32 诊断固件，仅让 Sensor 成功发布一次温度，后续仍采集但不产生新温度消息，Transport/Router/Retain 使用正式实现。Linux 临时只接收程序取消初始 LED 控制命令，其余接收流程保持正式实现。

先用正式 Linux 程序发布 LED 开启命令并接收状态，正常退出后不重启 STM32，再连续运行两次只接收程序，每次约 5 秒：

| 会话 ID | LED 状态条数/值 | 温度条数/值 |
|---|---|---|
| 4253687988 | 1 / 开启 | 1 / 35.171℃ |
| 1599019684 | 1 / 开启 | 1 / 35.171℃ |

两个新会话期间均无 LED 命令和新温度发布，仍得到同一条最后状态，验证新会话的两项 Retain 回放。每个会话窗口均未持续重复回放。首次种子会话收到两条相同温度：初次发布与新会话回放可能先后送达；当前实现不承诺这两条路径跨发送队列和 Transport 副本去重。

验证后重新烧录正式 `micro_stm32/Debug/micro_stm32.elf`，再次 `Verified OK`；板上已恢复每秒正常温度发布。临时诊断源码和程序均只放在 `/tmp`，没有写入正式业务代码。

原始日志：本机 `/tmp/mps-p4-seed.log`、`/tmp/mps-p4-replay1.log`、`/tmp/mps-p4-replay2.log`。正式固件恢复日志：`/tmp/mps-p4-restore-flash.log`。

## 最终正式版本运行

新正式 STM32 固件复位后，配合正式 Linux 程序正常运行约 300 秒。未在运行期间暂停 CPU、改变 READY 配置或注入压力。结束时发送 SIGTERM，直接等待应用进程返回，得到 `STEADY_EXIT=0`、`CLAIM=0`。

- 收到 301 条温度、1 条 LED 状态、302 份消息池样本，无握手/交换错误或线程异常退出。
- 消息池采样范围 0～7 块（0 是启动早期已排队的快照），最后占用 2 块，峰值 10 块；分配、retain、release 失败计数全为 0。
- RX、Control、High、Medium 队列峰值各为 1，Low 峰值为 8。启动积压产生 10 条 Low 日志丢弃；前 10 份队列样本以后，丢弃计数保持 10，未继续增长。

| 任务 | 配置栈字节 | 正式版本最小剩余字节 | 对应最大已用字节 |
|---|---:|---:|---:|
| Transport | 2048 | 1808 | 240 |
| Router | 1536 | 1356 | 180 |
| Control | 1024 | 828 | 196 |
| Sensor | 1024 | 764 | 260 |
| Log | 1024 | 352 | 672 |

运行结束后确认：无正式或临时测试进程残留、GPIO8 `edge=falling`、CLAIM=0，板上为正式 STM32 固件，Linux 正式程序保留在 `/tmp/mps_linux_app`。两个正式构建产物的 SHA-256 与本记录开头一致。

原始日志：本机 `/tmp/mps-p4-formal-steady.log`、`/tmp/mps-p4-formal-steady-result.log`。

## 验收结论

本轮约定的三项已完成：新会话 LED/温度 Retain 回放、Linux SPI 工作线程异常后的自动退出及引用清理、正式版本约 5 分钟运行与资源数据整理。短时验收通过不代表覆盖全部故障、长时间运行或压力边界；未进行 10,000 帧压力测试，OTA/Bootloader 不属于本轮范围。
