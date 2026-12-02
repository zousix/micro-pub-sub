# Micro-PubSub 可靠传输与恢复规范（v1）

## 1. 适用范围

本文档定义 SPI/GPIO 链路的超时、确认、重传、去重、会话重置和 Bus Recovery 行为。业务帧见 `business_frame.md`，链路头见 `link_header.md`，STM32任务状态见 `link_state_machine.md`。

可靠传输只证明消息已完整校验并提交给接收系统，不证明具体业务动作成功。业务结果必须通过对应状态 Topic 返回。

## 2. 初始时间参数

以下是 v1 的上板初始值，后续必须根据实测延迟和 Linux 调度数据调整，并集中放入配置头文件，禁止散落硬编码：

| 参数 | 初始值 | 计时起点 | 成功事件 |
|---|---:|---|---|
| `READY_TIMEOUT_MS` | 100 ms | 本端请求下一 SPI 阶段后 | STM32 READY达到有效电平 |
| `SPI_PHASE_TIMEOUT_MS` | 100 ms | NSS有效并开始链路头或业务帧交换后 | SPI/DMA完成且长度正确 |
| `ACK_TIMEOUT_MS` | 200 ms | Reliable 业务帧阶段发送完成后 | 后续合法链路头出现匹配 `ack_seq` |
| `RETRY_BACKOFF_BASE_MS` | 20 ms | 每次确认超时或可恢复失败后 | 对应退避时间结束 |
| `BUS_RECOVERY_BACKOFF_MS` | 20 ms | 物理链路复位完成后 | 重新允许链路头阶段 |

STM32使用 FreeRTOS Tick或硬件单调计时器；Linux使用 `CLOCK_MONOTONIC`。墙上时间、时区或系统日期变化不得影响超时。

## 3. SPI/GPIO 阶段完成条件

### 3.1 READY 超时

STM32只有在当前阶段的 TX/RX DMA缓冲区、方向和长度全部准备成功后才能声明 READY。Linux请求阶段后100 ms仍未看到 READY，判定 `READY_TIMEOUT`，不得强行提供 SPI时钟。

链路头和业务帧两个阶段分别等待 READY，不能用第一次 READY代替第二阶段准备完成。

### 3.2 SPI阶段超时

STM32以 SPI TX/RX DMA完成通知作为阶段完成事件；Linux以 SPI控制器调用成功返回、实际长度正确和耗时未超限作为完成条件。

任一端在100 ms内未完成固定24字节链路头或本次可变长度业务帧交换，判定 `SPI_PHASE_TIMEOUT`。硬件提前报告 DMA、SPI溢出或系统调用错误时立即失败，不等待超时结束。

## 4. Reliable 停止等待策略

v1 每个方向最多保留一条未确认 Reliable 消息：

1. 新消息取得新的非零 `tx_seq`；
2. 发送方保存完整业务帧和消息所有权；
3. 业务帧阶段完成后启动 `ACK_TIMEOUT_MS`；
4. 接收方完整校验、去重并成功提交消息后更新 `last_rx_seq`；
5. 接收方在后续合法链路头中返回 `ack_seq = last_rx_seq`；
6. 发送方收到当前 `session_id` 下匹配的 `ack_seq` 后释放消息块；
7. 未确认前不得用该序号发送新 Reliable 消息。

Best Effort 消息使用 `tx_seq = 0`，只发送一次，不等待 ACK、不重传，发送阶段完成后即可释放。

## 5. ACK-only 链路头

接收方没有业务帧但需要返回 ACK时，必须准备一个合法链路头：

```text
HAS_DATA = 0
valid_length = 0
wire_length = 0
tx_seq = 0
ack_seq = 待确认的对端Reliable序号
session_id = 当前链路会话
```

Linux为了读取 STM32的 ACK，也必须同时发送合法的空闲链路头；不能用24个任意占位字节代替，因为 STM32也会接收并校验 Linux链路头。

## 6. 重传

```text
MAX_RETRIES = 3
```

含义为初次发送后最多重传3次，总尝试次数最多4次。重传退避为：

```text
第1次：20 ms
第2次：40 ms
第3次：80 ms
```

每次重传必须保持：

- 相同 `session_id`；
- 相同非零 `tx_seq`；
- 相同业务帧字节和业务帧 CRC；
- 链路头设置 `RETRANSMIT = 1` 并重新计算链路头 CRC。

超过最大重传次数仍未确认，报告 `RETRY_EXHAUSTED`，不得把消息静默视为成功。

## 7. 接收、确认和去重

接收方只有在以下条件全部满足后才能推进 `last_rx_seq` 和 `ack_seq`：

- 链路头字段和 CRC有效；
- 链路 `session_id` 匹配；
- 业务帧长度和 CRC有效；
- Topic、方向、Payload长度和值有效；
- 消息已安全提交到接收队列或等价的接收所有权点。

停止等待模式下：

```text
tx_seq = 下一期望序号：新消息，只投递一次并确认
tx_seq = last_rx_seq：重复消息，不投递，只重新确认
其他非零序号：序号非法，不推进确认
```

CRC错误、阶段超时和只接收部分数据时，必须丢弃本次接收，不推进确认序号。

## 8. Bus Recovery

Bus Recovery用于恢复 SPI/GPIO物理和阶段状态，不等于重启 STM32，也不默认更换 `session_id`。

触发条件包括：

- READY超时；
- SPI/DMA阶段超时或硬件错误；
- NSS、READY或CLAIM出现非法状态；
- 连续链路头错误；
- 重传次数耗尽。

恢复顺序：

1. Linux停止提供 SPI时钟，使 NSS保持非活动；
2. Linux释放 CLAIM和本次 DATA_PENDING；
3. STM32撤销 READY；
4. 双方终止当前 SPI/DMA并清除溢出、DMA和GPIO错误状态；
5. 丢弃部分接收帧和本次不完整 RX缓冲区内容；
6. 保留尚未确认的 Reliable 发送消息及其原序号；
7. 等待 `BUS_RECOVERY_BACKOFF_MS`；
8. 若双方序号状态仍可信，则在相同 `session_id` 下重新从链路头阶段开始；
9. 若一端重启或序号基线已丢失，则执行会话重置。

连续3次 Bus Recovery仍无法恢复时，必须向上层报告明确故障，并停止无界重试。

## 9. 会话重置边界

以下情况保持当前会话：

- 偶发 CRC错误；
- READY或 SPI阶段单次超时；
- DMA/SPI可清除错误；
- ACK丢失但双方序号状态仍在。

以下情况建立新的 `session_id`：

- STM32重启并丢失 RAM序号状态；
- Linux进程重启并丢失链路状态；
- 双方无法重新建立一致的序号基线；
- 多次 Bus Recovery后确认当前会话不可恢复。

旧会话中未确认消息的结果具有不确定性，不能静默迁移成新会话的成功消息。上层必须收到失败结果，并通过状态 Topic重新确认实际设备状态。

## 10. 失败示例

Linux发送 `control/led`，`tx_seq = 10`。STM32收到的业务帧 CRC错误：

```text
STM32丢弃坏帧
-> 不执行开灯
-> 不更新last_rx_seq
-> 不返回ack_seq=10
-> Linux等待200 ms超时
-> Linux使用session_id不变、tx_seq=10、RETRANSMIT=1重传
-> STM32正确接收后只投递一次
-> 下一链路头返回ack_seq=10
-> Linux收到确认后释放消息块
```

如果 STM32已执行开灯但 ACK链路头损坏，Linux仍会重传10号消息。STM32通过 `tx_seq == last_rx_seq` 识别重复，只重新确认，不再次执行开灯。

## 11. 必测项目

- READY一直无效；
- 链路头 DMA和业务帧 DMA分别超时；
- 业务帧 CRC错误后成功重传；
- ACK丢失后重复帧不重复投递；
- 第1、2、3次重传成功及重传耗尽；
- Bus Recovery保留未确认 Reliable 消息；
- 一端重启后旧 `session_id` 被拒绝；
- 序号从 `UINT32_MAX` 回绕到1并跳过0；
- 10,000帧测试无重复业务执行和无法解释的丢失。
