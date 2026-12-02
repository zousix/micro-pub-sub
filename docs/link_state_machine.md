# STM32 Transport Task 链路状态机（v1）

## 1. 目标

状态机保证 STM32 SPI Slave严格区分链路头和业务帧阶段，所有 DMA缓冲区和链路状态只有一个任务拥有，并在超时或错误后回到可解释状态。

本阶段只定义行为，不实现 FreeRTOS和 HAL代码。超时及重传规则见 `reliability.md`，链路头格式见 `link_header.md`。

## 2. 单一所有者

只有 `Transport Task` 可以：

- 编码和修改链路头 TX缓冲区；
- 启动、终止或重新配置 SPI TX/RX DMA；
- 拉高或拉低 READY；
- 修改当前 `session_id`、发送序号和接收确认序号；
- 持有或释放未确认 Reliable 消息；
- 修改链路状态机状态。

GPIO、SPI和 DMA中断只记录事件并通知 Transport Task，不计算 CRC、不调用 Router、不修改消息所有权。

## 3. 状态列表

| 状态 | 中文含义 | 主要工作 |
|---|---|---|
| `NO_SESSION` | 尚未建立会话 | 等待或发起会话重置握手 |
| `IDLE` | 链路空闲 | 等待本地消息、待发送 ACK或 Linux请求 |
| `PREPARE_HEADER` | 准备链路头 | 选择待发消息、编码24字节链路头、启动DMA |
| `WAIT_HEADER` | 等待链路头交换 | READY有效，等待24字节 DMA完成或超时 |
| `CHECK_HEADER` | 检查对端链路头 | 检查CRC、flags、长度、序号和会话 |
| `PREPARE_DATA` | 准备业务帧阶段 | 计算线路长度、填充TX、准备RX并启动DMA |
| `WAIT_DATA` | 等待业务帧交换 | READY有效，等待可变长度 DMA完成或超时 |
| `VERIFY_DATA` | 检查收到的业务帧 | 检查长度、CRC、Topic、Payload和去重 |
| `COMPLETE` | 完成本次事务 | 保存确认状态、等待CLAIM释放并清理临时状态 |
| `RECOVERY` | 链路恢复 | 撤销READY、终止DMA、清错误并决定是否重建会话 |

## 4. 总体状态图

```text
                 会话建立成功
  NO_SESSION ─────────────────────> IDLE
       ^                              │
       │                              │ 本地消息/ACK待发
       │                              │ 或Linux请求且CLAIM有效
       │                              v
       │                       PREPARE_HEADER
       │                              │ DMA启动成功
       │                              v
       │                         WAIT_HEADER
       │                              │ 24字节DMA完成
       │                              v
       │                         CHECK_HEADER
       │                         /            \
       │              双方都无数据            有任一方数据
       │                       v                v
       │                   COMPLETE      PREPARE_DATA
       │                                         │ DMA启动成功
       │                                         v
       │                                    WAIT_DATA
       │                                         │ DMA完成
       │                                         v
       │                                    VERIFY_DATA
       │                                         │
       │                                         v
       │                                    COMPLETE
       │                                         │ CLAIM释放
       │                                         v
       └──────── 会话状态丢失 ──────────────── IDLE

  任一准备失败、DMA错误、阶段超时或握手非法 ──> RECOVERY
  RECOVERY ── 状态仍可信 ──> IDLE
  RECOVERY ── 序号基线丢失 ──> NO_SESSION
```

## 5. 正常事务

### 5.1 IDLE

Transport Task阻塞等待以下任一事件：

- Linux的 DATA_PENDING或 CLAIM达到有效电平；
- STM32本地发送队列由空变为非空；
- 有新的 `ack_seq` 需要返回；
- 需要发送会话或错误控制状态。

GPIO使用电平语义。中断只负责唤醒，Task醒来后必须重新读取实际电平，避免丢失边沿造成永久等待。

### 5.2 PREPARE_HEADER

Transport Task：

1. 确认当前 CLAIM和请求状态允许开始事务；
2. 按 QoS选择本端待发业务帧，或选择 ACK-only链路头；
3. 编码24字节 `header_tx` 并计算链路头 CRC；
4. 清理 `header_rx`；
5. 启动24字节 SPI Slave TX/RX DMA；
6. 只有 DMA启动成功后才声明 READY；
7. 进入 `WAIT_HEADER` 并启动 READY/SPI阶段计时。

DMA启动失败直接进入 `RECOVERY`，不得声明 READY。

### 5.3 WAIT_HEADER

等待 DMA完成事件。正常完成后立即撤销 READY并进入 `CHECK_HEADER`。

以下情况进入 `RECOVERY`：

- 100 ms内没有 DMA完成；
- DMA或 SPI报告错误；
- CLAIM在完整事务完成前异常释放；
- NSS或实际传输长度不符合24字节阶段要求。

### 5.4 CHECK_HEADER

按顺序检查对端链路头长度、magic、CRC、版本、保留位、flags组合、长度范围和 `session_id`。

- 双方均 `HAS_DATA = 0`：不执行第二阶段，进入 `COMPLETE`；
- 任一方 `HAS_DATA = 1`：计算双方 `wire_length` 的较大值，进入 `PREPARE_DATA`；
- 链路头无效：不进入业务帧阶段，进入 `RECOVERY`或会话重置。

### 5.5 PREPARE_DATA

Transport Task：

1. 计算 `clock_length = max(local_wire_length, peer_wire_length)`；
2. 验证长度不超过267字节静态 DMA缓冲区；
3. 把本端完整业务帧放入 `data_tx`；
4. 本端较短时，在有效部分之后填充零；
5. 清理或标记 `data_rx` 的本次接收范围；
6. 启动 `clock_length` 字节 TX/RX DMA；
7. DMA启动成功后再次声明 READY；
8. 进入 `WAIT_DATA`。

### 5.6 WAIT_DATA

等待业务帧阶段 DMA完成。完成后撤销 READY并进入 `VERIFY_DATA`。

DMA错误、100 ms阶段超时、CLAIM提前释放或 NSS边界异常均进入 `RECOVERY`。部分接收数据必须丢弃。

### 5.7 VERIFY_DATA

只解析对端链路头声明的 `valid_length` 字节，忽略后续线路 Padding。

检查顺序：

1. 业务帧总长度与内部 `payload_length` 一致；
2. 业务帧 CRC正确；
3. 版本、类型和保留 flags有效；
4. Topic存在且方向、长度和值合法；
5. Reliable序号属于新消息或可识别的重复消息。

处理结果：

```text
新Reliable消息：安全提交一次，更新last_rx_seq并准备后续ack_seq
重复Reliable消息：不再投递，只保留/重发相同ack_seq
Best Effort消息：合法则投递一次，不建立等待确认状态
坏业务帧：丢弃，不更新last_rx_seq，不确认该序号
```

单次业务帧 CRC或语义错误不必立即重置整个 SPI会话；完成物理事务后由发送方因未收到 ACK而重传。无法解释的长度、DMA边界或持续错误才进入 `RECOVERY`。

### 5.8 COMPLETE

Transport Task：

- 保存下一次要发送的 `ack_seq`；
- 保留尚未被对端确认的本端 Reliable 消息；
- 释放本次接收临时所有权；
- 等待 Linux释放 CLAIM；
- 清理事务级长度、Padding和计时状态；
- 返回 `IDLE`。

CLAIM在规定时间内未释放视为握手异常并进入 `RECOVERY`。

## 6. RECOVERY

进入恢复状态后必须按固定顺序：

1. 撤销 READY；
2. 终止当前 SPI和 TX/RX DMA；
3. 清除 SPI溢出、DMA和GPIO错误标志；
4. 丢弃部分接收帧；
5. 保留尚未确认的本端 Reliable消息及原 `tx_seq`；
6. 等待恢复退避时间；
7. 检查 CLAIM、NSS和请求线已返回可接受空闲电平；
8. 序号状态仍可信时保持 `session_id` 并返回 `IDLE`；
9. 一端重启或序号状态丢失时进入 `NO_SESSION`。

恢复过程不能无界循环。连续3次恢复失败后向上层报告链路故障，停止普通业务传输，等待明确重置或外部干预。

## 7. 中断与Task事件

中断只产生事件：

```text
EV_GPIO_REQUEST
EV_HEADER_DMA_DONE
EV_DATA_DMA_DONE
EV_DMA_ERROR
EV_SPI_ERROR
EV_TIMEOUT
```

Transport Task读取事件后，根据当前状态决定是否合法。例如在 `WAIT_HEADER` 收到 `EV_HEADER_DMA_DONE` 合法；在 `IDLE` 收到相同事件属于状态异常，进入恢复并记录错误。

## 8. 缓冲区所有权

建议 v1 使用静态缓冲区：

```text
header_tx[24]
header_rx[24]
data_tx[267]
data_rx[267]
```

DMA运行时：

- CPU不得修改对应 TX缓冲区；
- CPU不得解析尚未完成的 RX缓冲区；
- 缓冲区必须位于 STM32F4 DMA可访问 SRAM，禁止放入 DMA不可访问的 CCM；
- DMA完成中断只转移控制权，不直接运行 Router或应用回调。

## 9. 必测状态转换

- `IDLE -> PREPARE_HEADER -> WAIT_HEADER -> CHECK_HEADER -> COMPLETE`（仅链路头/ACK）；
- 完整双阶段正常事务；
- 链路头 DMA启动失败；
- 链路头和业务帧阶段分别超时；
- CLAIM在两个阶段之间保持、提前释放和迟迟不释放；
- 坏链路头直接恢复且不交换业务帧；
- 坏业务帧不确认，随后同序号重传成功；
- 重复 Reliable消息不重复投递；
- Recovery保持原会话重传；
- 重启后进入 `NO_SESSION` 并建立新会话。
