# Micro-PubSub SPI 链路头规范（v1）

## 1. 作用

链路头是每次 SPI Payload 事务之前交换的固定长度运输说明。它负责：

- 声明本端是否有业务帧以及业务帧长度；
- 携带可靠消息发送序号和对端确认序号；
- 区分不同链路会话；
- 表示重传、会话重置和链路错误状态；
- 使用独立 CRC 检测链路头损坏。

业务帧说明“消息是什么”，链路头说明“消息怎样可靠运输”。业务帧格式见 `business_frame.md`。

## 2. 编码原则

- 链路头固定为24字节；
- 所有多字节整数使用小端序；
- 禁止直接发送 C 结构体内存；
- 双端必须按照固定偏移显式编码和解码；
- 链路头交换与业务帧交换是两个独立的 SPI 阶段；
- Linux 是 SPI Master，只有 STM32准备好 Slave DMA 并声明 READY 后才能提供时钟。

## 3. 链路头格式

| 偏移 | 长度 | 字段 | v1 规则 |
|---:|---:|---|---|
| 0 | 2 | `magic` | 固定字节 `0x4D 0x4C`，ASCII `ML` |
| 2 | 1 | `version` | 固定为 `0x01` |
| 3 | 1 | `flags` | 链路状态位，未定义 bit 必须为0 |
| 4 | 2 | `valid_length` | 有效业务帧长度，`uint16_t`，范围0～267 |
| 6 | 2 | `wire_length` | 本端请求的 Payload 阶段线路长度，`uint16_t` |
| 8 | 4 | `tx_seq` | 本端 Reliable 消息序号，`uint32_t` |
| 12 | 4 | `ack_seq` | 已接收的对端 Reliable 消息序号，`uint32_t` |
| 16 | 4 | `session_id` | 链路会话编号，`uint32_t` |
| 20 | 2 | `reserved` | 保留，固定为 `0x0000` |
| 22 | 2 | `header_crc16` | 前22字节的 CRC-16，小端序 |

## 4. flags

| bit | 掩码 | 名称 | 中文说明 |
|---:|---:|---|---|
| 0 | `0x01` | `HAS_DATA` | 本端本次有业务帧 |
| 1 | `0x02` | `RETRANSMIT` | 本次发送的是未确认 Reliable 消息的重传 |
| 2 | `0x04` | `SESSION_RESET` | 请求或确认重建链路会话 |
| 3 | `0x08` | `LINK_ERROR` | 报告链路错误并进入恢复流程 |
| 4～7 | — | Reserved | 保留，必须为0 |

字段组合必须满足：

```text
HAS_DATA = 0：valid_length = 0，wire_length = 0，tx_seq = 0
HAS_DATA = 1：valid_length = 11～267
RETRANSMIT = 1：HAS_DATA = 1，且 tx_seq 非0
SESSION_RESET = 1：不携带业务帧，长度、tx_seq 和 ack_seq 均为0
LINK_ERROR = 1：v1 不携带业务帧，进入恢复流程
```

Best Effort 业务帧允许 `HAS_DATA = 1` 且 `tx_seq = 0`。Reliable 业务帧的 `tx_seq` 必须非0。

## 5. valid_length、wire_length 与 Padding

`valid_length` 是完整有效业务帧的长度，不包括 SPI Padding：

```text
valid_length = 11 + business_payload_length
```

v1 不在本端业务帧后主动增加对齐 Padding，因此正常情况下：

```text
wire_length = valid_length
```

保留 `wire_length` 字段是为了显式表达任务书要求的线上长度，并为以后可能的线路编码或对齐扩展预留兼容位置。

双方交换链路头后，Payload 阶段的最终时钟字节数为：

```text
payload_clock_length = max(Linux.wire_length, STM32.wire_length)
```

较短方向在自身 `wire_length` 之后发送占位字节。这些由反方向长度产生的 Padding：

- 不属于业务帧；
- 不计入 `valid_length`；
- 不参与业务帧 CRC；
- 不得交给 Router。

## 6. 固定24字节链路头如何交换

交换前双方分别准备24字节发送和接收缓冲区。STM32先启动 SPI Slave DMA，再声明 READY。Linux看到 READY 后拉低 NSS并执行一次24字节全双工传输：

```text
Linux header_tx  --MOSI--> STM32 header_rx
Linux header_rx  <--MISO-- STM32 header_tx
```

Linux每提供8个时钟，两个方向同时移动1字节。因此双方的链路头不是先后发送，而是在同一个24字节 SPI 阶段中同时交换。

链路头阶段结束后，NSS回到非活动电平。双方验证对端链路头并计算 `payload_clock_length`；如果需要 Payload 阶段，STM32重新准备对应长度的 DMA并再次声明 READY，Linux再发起第二次 SPI 传输。

`CLAIM` 必须覆盖完整的链路头和 Payload 两个阶段，防止其他事务插入；NSS 用于标记每个 SPI 硬件阶段的边界。

## 7. CRC-16

链路头与业务帧使用相同的 `CRC-16/CCITT-FALSE` 参数：

```text
poly    = 0x1021
init    = 0xFFFF
refin   = false
refout  = false
xorout  = 0x0000
```

CRC覆盖偏移0～21的全部22字节，不包括 `header_crc16` 字段自身。CRC数值以小端序写入偏移22～23。

任一端发现对端链路头长度不足、magic错误、字段组合非法或 CRC 不一致时，都不得进入正常 Payload 交换。双方通过 READY/CLAIM 超时退出当前阶段，并进入链路恢复。

## 8. Reliable、确认和去重

v1 每个方向最多保留一条未确认的 Reliable 消息，使用停止等待策略：

1. 新 Reliable 消息使用新的非零 `tx_seq`；
2. 发送方在收到匹配的 `ack_seq` 前保留完整消息块；
3. 超时重传必须复用原 `tx_seq`，并设置 `RETRANSMIT`；
4. 接收方成功校验并且只投递一次后，更新 `last_rx_seq`；
5. 收到与 `last_rx_seq` 相同的重复序号时，只重新确认，不再次投递；
6. 发送方收到匹配确认后才能释放未确认消息块。

序号0保留。新会话第一条 Reliable 消息从1开始；`UINT32_MAX` 的下一序号回绕为1，跳过0。回绕必须通过主机测试验证。

Best Effort 消息使用 `tx_seq = 0`，发送一次后释放，不等待确认或重传。

链路 ACK 只表示消息已可靠校验并提交给接收系统，不表示具体业务动作已经成功。例如 LED 是否真正打开，仍以 `state/led` Topic 为准。

## 9. session_id 与会话重置

链路 `session_id` 用于区分重启前后的序号空间，与 OTA `session_id` 无关。

已建立会话时，双方链路头必须携带相同的非零 `session_id`。Linux负责生成新的非零32位随机会话编号。

STM32重启且没有有效会话时：

1. STM32发送 `SESSION_RESET = 1`、`session_id = 0`，其他长度和序号字段为0；
2. Linux生成新 `session_id`，清理旧序号状态，并用 `SESSION_RESET` 发送新编号；
3. STM32接受新编号、清理旧序号状态，并用 `SESSION_RESET` 回显相同编号；
4. Linux看到相同编号后进入正常会话，Reliable 序号从1重新开始。

普通 CRC、DMA 或握手超时但双方状态未丢失时不更换 `session_id`，应保留未确认消息并执行 Bus Recovery 后重传。只有一端重启、状态丢失或确定无法恢复序号基线时才重建会话。

旧会话中尚未确认的业务消息不得被静默视为成功。上层必须收到明确失败，并通过状态 Topic 重新确认设备实际状态。

## 10. 一次完整交换

```text
Linux声明CLAIM
  -> STM32准备24字节链路头DMA并声明READY
  -> NSS有效，双方全双工交换24字节链路头
  -> NSS无效，双方校验链路头并计算Payload阶段长度
  -> STM32准备Payload DMA并再次声明READY
  -> NSS有效，双方全双工交换业务帧与必要Padding
  -> NSS无效，双方校验业务帧、序号和Topic
  -> 成功接收的Reliable序号放入下一次链路头的ack_seq
  -> Linux释放CLAIM
```

如果双方均为 `HAS_DATA = 0`，则本次只交换链路头，不执行 Payload 阶段。

## 11. 接收检查顺序

接收方至少依次检查：

1. 链路头恰好24字节；
2. `magic = 0x4D 0x4C`；
3. 链路头 CRC 正确；
4. `version = 1`，保留 flags 与 `reserved` 为0；
5. flags、长度和序号组合一致；
6. 正常会话中的 `session_id` 与本地一致；
7. Payload 阶段长度可安全放入已准备的静态 DMA 缓冲区；
8. 业务帧长度、CRC、Topic、方向和值全部有效；
9. Reliable 序号为下一新序号或可识别的重复序号；
10. 全部通过后才更新 `last_rx_seq` 和后续 `ack_seq`。

任何错误都不得推进确认序号，也不得重复调用业务处理函数。
