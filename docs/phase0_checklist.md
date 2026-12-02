# Phase 0 一致性与验收清单

状态：Phase 0已关闭。i.MX6ULL实机运行和SPI/GPIO联调延期到板级阶段，不影响Phase 1主机纯逻辑开发。

## 1. 已冻结的协议选择

- 多字节整数使用小端序；
- 最大业务Payload为256字节，最大业务帧为267字节；
- 业务帧和链路头均显式逐字段编解码，禁止直接转换C结构体；
- CRC、序号、ACK、重传、去重和会话恢复按对应规范执行；
- Linux是SPI Master，STM32是SPI Slave；
- 链路头和业务帧采用两阶段全双工交换；
- GPIO只表示阶段准备和事务占用，业务确认由 `ack_seq` 完成。

## 2. 文档交付物

- [x] Topic目录：`topic_catalog.md`
- [x] 业务帧：`business_frame.md`
- [x] 链路头：`link_header.md`
- [x] 错误码：`error_codes.md`
- [x] 可靠性与恢复：`reliability.md`
- [x] STM32链路状态机：`link_state_machine.md`
- [x] 系统分层和任务/线程：`task_threads.md`
- [x] 消息所有权：`message_ownership.md`
- [x] 静态内存预算：`memory_budget.md`

## 3. 构建交付物

- [x] PC CMake + CTest smoke工程；
- [x] STM32F407最小交叉编译工程文件；
- [x] i.MX6ULL Linux最小交叉编译工程文件；
- [x] 使用 `arm-none-eabi-gcc` 完成STM32实际构建，生成 `.elf`、`.bin` 和 `.map`；
- [x] 使用 `arm-linux-gnueabihf-gcc` 完成Linux 32位ARM EABI5实际交叉编译；
- [ ] 将Linux ARM程序复制到i.MX6ULL并实际运行。

工程文件存在不等于目标板已验证。i.MX6ULL实机运行和SPI/GPIO联调因当前没有硬件而延期到板级阶段，不作为Phase 0交叉编译工程的阻塞项，也不得宣称已经验证。

## 4. PC检查

```bash
cmake -S . -B build
cmake --build build --verbose
ctest --test-dir build --output-on-failure
```

Phase 1开始前还要把固定测试向量转化为自动测试：

- 最小、最大和错误长度业务帧；
- CRC已知向量和故障注入；
- 链路头字段、flags和保留位；
- Reliable ACK、重传与重复消息；
- 句柄代数、引用计数和失败回滚；
- QoS队列满、覆盖、丢弃与背压；
- Retain替换和新订阅者回放。

## 5. Phase 0关闭条件

只有同时满足以下条件才能宣布Phase 0完成：

1. 所有文档之间的Topic、字段长度、CRC范围和超时值一致；
2. PC smoke测试通过；
3. STM32最小工程真实生成 `.elf` 和 `.bin`；
4. Linux最小工程真实交叉编译为目标SoC架构；
5. Git工作区只包含有意保留的修改；
6. 本清单未完成项已有明确原因和下一步。
