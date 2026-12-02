# Micro-PubSub Topic 目录

  ## 约定

  - Linux SoC 是 SPI Master。
  - STM32 是 SPI Slave。
  - Topic ID 0x0000 保留，表示无效 Topic。
  - 多字节整数在线路上使用小端序。
  - Retain 表示是否保存该 Topic 的最后一条消息。

  ## Topic 表

  | ID | Topic 路径 | 方向 | Payload 类型 | 最大长度 | QoS | 优先级 | Retain | 允许分片 |
  |---|---|---|---|---:|---|---|---|---|
  | `0x0001` | `control/led` | Linux → STM32 | `uint8_t` | 1 字节 | Reliable | High | 否 | 否 |
  | `0x0002` | `state/led` | STM32 → Linux | `uint8_t` | 1 字节 | Reliable | High | 是 | 否 |
  | `0x0003` | `sensor/temperature` | STM32 → Linux | `int32_t` | 4 字节 | Best Effort | Medium | 是 | 否 |
  | `0x0004` | `log/debug` | STM32 → Linux | UTF-8 字节 | 128 字节 | Best Effort | Low | 否 | 否 |
  | `0x0005` | `log/error` | STM32 → Linux | 结构化错误 | 128 字节 | Reliable | Medium | 否 | 否 |
  | `0x0006` | `system/fault` | STM32 → Linux | `uint8_t` | 1 字节 | Reliable | High | 是 | 否 |
  | `0x0007` | `ota/start` | Linux → STM32 | OTA 会话头 | 16 字节 | Reliable | High | 否 | 否 |
  | `0x0008` | `ota/data` | Linux → STM32 | OTA 数据块 | 256 字节 | Reliable | High | 否 | 否 |
  | `0x0009` | `ota/end` | Linux → STM32 | `uint32_t` | 4 字节 | Reliable | High | 否 | 否 |
  | `0x000A` | `ota/status` | STM32 → Linux | OTA 状态 | 12 字节 | Reliable | High | 是 | 否 |
  | `0x000B` | `ota/cancel` | Linux → STM32 | `uint32_t` | 4 字节 | Reliable | High | 否 | 否 |
  | `0x000C` | `system/boot` | STM32 → Linux | 启动状态 | 12 字节 | Reliable | Medium | 是 | 否 |

  ## Payload 定义

  ### `control/led`

  ```text
  0：关闭 LED
  1：打开 LED
  其他值：非法，接收端必须拒绝
  ```

  ### `state/led`

  ```text
  0：LED 当前关闭
  1：LED 当前打开
  其他值：非法，接收端必须拒绝
  ```

  ### `sensor/temperature`

  ```text
  编码类型：int32_t
  字节顺序：小端序
  单位：0.001 ℃
  合法范围：-40000 ～ 125000

  示例：
  -5250  表示 -5.250 ℃
  25375  表示 25.375 ℃
  100000 表示 100.000 ℃

  超出合法范围的值必须拒绝。
  ```

  ### `log/debug`

  ```text
  编码：UTF-8
  长度：1 ～ 128 字节
  线路 Payload 只包含实际文本字节，不包含 C 字符串结尾的 `\0`。

  空日志、非法 UTF-8 和超过 128 字节的日志必须拒绝。
  日志在队列满或链路拥塞时可丢弃，但必须增加丢弃计数。
  ```

  ### `log/error`

  ```text
  Payload 长度：4 ～ 128 字节

  偏移  长度  字段          编码
  0     2     error_code    uint16_t，小端序，0 为无效值
  2     1     severity      uint8_t：1=Warning，2=Error，3=Fatal
  3     1     module_id     uint8_t，0 为无效值
  4     0~124 detail        可选 UTF-8 字节，不包含 C 字符串结尾的 `\0`

  detail 长度 = Payload 总长度 - 4。
  非法 severity、无效编号、非法 UTF-8 或超长 Payload 必须拒绝。
  错误码和模块编号将在独立错误码文档中定义。
  ```

  ### `system/fault`

  ```text
  0：当前无故障
  1：当前存在故障
  其他值：非法，接收端必须拒绝

  该 Topic 只表示当前是否存在故障；具体故障详情由 `log/error` 报告。
  ```

  ### `ota/start`

  ```text
  Payload 长度：固定 16 字节

  偏移  长度  字段           编码
  0     4     session_id     uint32_t，小端序，0 为无效值
  4     4     image_size     uint32_t，小端序，单位为字节
  8     4     image_crc32    uint32_t，小端序
  12    4     image_version  uint32_t，小端序，单调递增版本号

  STM32 必须拒绝以下请求：
  - session_id 为 0；
  - image_size 为 0 或超过备用 App 分区容量；
  - image_version 不符合升级或防回滚策略；
  - 已经存在另一个未结束的 OTA 会话。

  v1 固定写入当前非活动 App 槽，目标槽由 Boot Metadata 决定，
  不允许 Linux 通过 Payload 任意指定 Flash 槽或地址。

  完整固件使用 CRC-32/ISO-HDLC：

  poly    = 0x04C11DB7
  init    = 0xFFFFFFFF
  refin   = true
  refout  = true
  xorout  = 0xFFFFFFFF
  check("123456789") = 0xCBF43926

  CRC 范围严格为固件文件偏移 [0, image_size) 的原始字节，
  不包含 ota/start 字段、ota/data 的 session_id/offset、业务帧头、
  CRC 字段或 SPI Padding。image_crc32 数值在 ota/start 中按小端序编码。
  生产环境还必须使用数字签名验证固件来源；CRC-32 只检测意外损坏。
  ```

  ### `ota/data`

  ```text
  Payload 长度：9 ～ 256 字节

  偏移  长度   字段        编码
  0     4      session_id  uint32_t，小端序
  4     4      offset      uint32_t，小端序，相对于固件起始位置
  8     1~248  data        固件原始字节

  写入地址 = 备用 App 分区起始地址 + offset。
  只有 data 写入固件分区；session_id 和 offset 是传输元数据。

  STM32 必须拒绝以下数据块：
  - 当前没有活动 OTA 会话；
  - session_id 与当前会话不匹配；
  - data 长度为 0 或超过 248 字节；
  - offset 或 offset + data 长度超出 ota/start 声明的 image_size。

  完整固件由 Linux 主动切成多个带 offset 的 ota/data 消息。
  单个 ota/data 不再使用通用传输分片。
  连续发送 OTA 数据时必须允许其他 High 优先级控制和故障消息插入。
  ```

  ### `ota/end`

  ```text
  Payload 长度：固定 4 字节

  偏移  长度  字段        编码
  0     4     session_id  uint32_t，小端序，0 为无效值

  STM32 必须在当前 OTA 会话存在、session_id 匹配且已接收长度等于
  ota/start 声明的 image_size 时，才开始完整固件 CRC-32 校验。

  传输 ACK 只表示 ota/end 已送达；校验进度和业务结果必须通过
  ota/status 返回。
  ```

  ### `ota/status`

  ```text
  Payload 长度：固定 12 字节

  偏移  长度  字段           编码
  0     4     session_id     uint32_t，小端序
  4     1     state          uint8_t
  5     1     progress       uint8_t，范围 0~100
  6     2     error_code     uint16_t，小端序
  8     4     received_size  uint32_t，小端序，单位为字节

  state 枚举：
  0 = Invalid
  1 = Ready
  2 = Receiving
  3 = Verifying
  4 = Success
  5 = Failed
  6 = Canceled

  未知 state、progress 超过 100、received_size 超过 image_size 或状态与错误码矛盾时必须拒绝。
  Success 状态的 progress 必须为 100 且 error_code 必须为 0。
  Failed 状态的 error_code 必须为非 0。

  该 Topic 保留最后状态；Linux 重新订阅后必须检查 session_id，
  不得将旧会话的 Retained 状态误认为当前会话。
  ```

  P5的实际错误码见 [ota/status业务结果](error_codes.md)，与log/error的历史预留模块码独立。Success表示固件校验和待试运行记录提交成功；新App的健康确认发生在复位后。

  ### `ota/cancel`

  ```text
  Payload 长度：固定 4 字节

  偏移  长度  字段        编码
  0     4     session_id  uint32_t，小端序，0 为无效值

  STM32 只能取消与当前活动 OTA 会话匹配的 session_id。
  session_id 不匹配或当前没有活动会话时，必须返回明确业务错误，不得改变其他会话状态。

  取消成功后，STM32 必须：
  - 停止接受后续 ota/data；
  - 将未完整的备用 App 槽标记为不可启动；
  - 清理当前 OTA 会话状态；
  - 发布 state=Canceled 的 ota/status。

  传输 ACK 只表示 ota/cancel 已送达；取消是否成功以 ota/status 为准。
  该命令不保留、不分片，且重复收到时不得损坏已有有效应用。
  ```

  ### `system/boot`

  ```text
  Payload 长度：固定 12 字节

  偏移  长度  字段          编码
  0     4     boot_count    uint32_t，小端序，单调递增启动计数
  4     4     app_version   uint32_t，小端序
  8     1     reset_reason  uint8_t
  9     1     active_slot   uint8_t
  10    1     boot_status   uint8_t
  11    1     reserved      uint8_t，必须为 0

  reset_reason 枚举：
  0 = Invalid
  1 = PowerOn
  2 = ResetPin
  3 = Watchdog
  4 = Software
  5 = Brownout
  6 = Other

  active_slot 枚举：
  0 = Invalid
  1 = AppA
  2 = AppB

  boot_status 枚举：
  0 = Invalid
  1 = Normal
  2 = Trial
  3 = RolledBack

  未知枚举值、reserved 非 0 或 Payload 长度不是 12 时必须拒绝。
  该 Topic 保留最后一次启动状态，使 Linux 重新订阅后能立即获取当前版本和运行槽。
  boot_count 持久化实现必须考虑 Flash 擦写寿命、磨损均衡和掉电一致性。
  ```
