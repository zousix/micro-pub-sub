# Micro-PubSub 业务帧规范（v1）

## 1. 作用

业务帧用于在 Linux SoC 与 STM32 之间携带 Topic 消息。它规定字段的位置、宽度、字节序、最大长度和完整性校验，使两端能够显式编码和解码同一份线路数据。

业务帧与 SPI 链路头职责不同：

- 链路头负责本次 SPI 事务的有效长度、线上长度、序号、确认和链路状态；
- 业务帧负责协议版本、消息类型、Topic、Payload 和业务帧 CRC。

## 2. 字节序与编码原则

- 所有多字节整数在线路上使用小端序；
- 禁止直接发送 C 结构体的内存表示；
- 两端必须按照本文规定的偏移显式编码和解码字段；
- 业务帧内部不做对齐，也不插入 Padding；
- SPI 全双工事务所需的 Padding 只能放在完整业务帧之后，不属于业务帧。

## 3. 帧格式

| 偏移 | 长度 | 字段 | v1 规则 |
|---:|---:|---|---|
| 0 | 2 | `magic` | 固定字节 `0x4D 0x50`，ASCII `MP` |
| 2 | 1 | `version` | 固定为 `0x01` |
| 3 | 1 | `message_type` | `0x01` = `PUBLISH`；其他值保留 |
| 4 | 1 | `flags` | v1 必须为 `0x00`；所有 bit 保留 |
| 5 | 2 | `topic_id` | `uint16_t`，小端序，`0x0000` 无效 |
| 7 | 2 | `payload_length` | `uint16_t`，小端序，范围 `0～256` |
| 9 | N | `payload` | N 等于 `payload_length` |
| 9 + N | 2 | `crc16` | `uint16_t`，小端序 |

固定开销为 11 字节，因此：

```text
business_frame_length = 11 + payload_length
最大业务帧长度 = 11 + 256 = 267 字节
```

业务帧层允许 `payload_length = 0`，但 Router 仍须根据 Topic 目录检查该 Topic 是否允许空 Payload。当前 Topic 目录中的业务 Topic 都不接受空 Payload。

## 4. 字段语义

### 4.1 magic

`0x4D 0x50` 表示该数据使用 Micro-PubSub 业务帧协议。接收方遇到其他值必须拒绝，不得继续按本协议解释。

### 4.2 version

当前只支持版本 `1`。收到不支持的版本时必须拒绝整帧，不得猜测新版本字段的含义。

### 4.3 message_type

v1 只定义：

```text
0x01 = PUBLISH（发布 Topic 消息）
```

传输确认不使用业务帧消息类型表达，而由链路头中的确认序号表达。`0x00` 和 `0x02～0xFF` 在 v1 中保留，接收方必须拒绝。

### 4.4 flags

v1 暂不启用任何标志位，8 个 bit 全部保留，所以 `flags` 必须为 `0x00`。非零值表示当前实现不理解某项扩展，必须拒绝。

未来版本可以定义某一 bit 的语义；在正式定义前不得发送该 bit。

### 4.5 topic_id

`topic_id` 用于 Router 查找静态 Topic 目录并选择处理函数。方向、Topic Payload 长度、数值范围、QoS 和 Retain 规则见 `docs/topic_catalog.md`。

### 4.6 payload_length 与 payload

`payload_length` 只表示业务 Payload 的字节数，不包括固定字段、CRC 或 SPI Padding。

接收方必须验证：

```text
payload_length <= 256
link_valid_length == 11 + payload_length
```

`link_valid_length` 来自链路头。线路事务可能因反方向消息更长而包含额外 Padding，但 Padding 不计入 `link_valid_length`。

## 5. CRC-16

业务帧使用 `CRC-16/CCITT-FALSE`：

| 参数 | 值 |
|---|---|
| `poly` | `0x1021` |
| `init` | `0xFFFF` |
| `refin` | `false` |
| `refout` | `false` |
| `xorout` | `0x0000` |
| 标准检查输入 | ASCII `123456789` |
| 标准检查结果 | `0x29B1` |

CRC 计算范围为偏移 0 开始，直到 Payload 最后一个字节为止：

```text
magic + version + message_type + flags
+ topic_id + payload_length + payload
```

以下内容不参与业务帧 CRC：

- `crc16` 字段自身；
- 完整业务帧之后的 SPI Padding。

CRC 数值在线路上使用小端序。例如 CRC 数值为 `0x29B1` 时，线路字节为 `B1 29`。

CRC 只能检测意外数据损坏，不能验证发送者身份，也不能替代 OTA 数字签名。

## 6. 编解码检查顺序

接收方在访问可变长度字段或投递业务前，至少执行以下检查：

1. 链路头声明的有效长度至少为 11 字节；
2. `magic` 等于 `0x4D 0x50`；
3. `payload_length` 不超过 256，且计算总长度时不会溢出；
4. 链路有效长度严格等于 `11 + payload_length`；
5. 重新计算并比较 CRC-16；
6. `version`、`message_type` 和 `flags` 均受 v1 支持；
7. Router 检查 Topic 是否存在、方向、Topic Payload 长度和数值是否合法；
8. 全部通过后才能投递给订阅者或执行业务处理函数。

任何一步失败都不得执行业务消息。CRC 错误、无效帧和 SPI Padding 都不得交给 Router。

## 7. 开灯帧示例

下面是 `control/led` 发布“打开 LED”的完整业务帧：

```text
偏移  字节       含义
0     4D         magic：M
1     50         magic：P
2     01         version：v1
3     01         message_type：PUBLISH
4     00         flags
5-6   01 00      topic_id：0x0001（control/led）
7-8   01 00      payload_length：1
9     01         payload：打开 LED
10-11 CD 65      crc16：计算结果为 0x65CD，以小端序写入
```

该帧有效长度为12字节。若同一次全双工 SPI 事务的反方向有效帧为15字节，则本方向在完整业务帧之后发送3字节 Padding；链路有效长度仍为12，业务帧 CRC也仍只覆盖前10个待校验字节。
