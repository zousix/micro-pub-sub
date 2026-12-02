# Micro-PubSub 错误码表（v0.1）

本文档定义 STM32 与 Linux 共同使用的错误模块和错误码。错误编号由本项目自行制定；协议投入使用后，不应随意改变已有编号的含义。

## 编码规则

- `module_id`：表示哪个模块发现了错误，类型为 `uint8_t`。
- `error_code`：表示该模块内的具体错误，类型为 `uint16_t`，在线路上使用小端序。
- `error_code = 0`：统一表示没有错误。
- 同一个 `error_code` 可以出现在不同模块中，解释时必须同时查看 `module_id`。
- `log/error`（Topic ID `0x0005`）同时携带 `module_id` 和 `error_code`。
- `ota/status` 不携带 `module_id`；P5实际实现使用独立的 `MPS_OTA_ERROR_*` 业务结果编号，见下方专表。不要用历史预留的 `log/error` OTA模块表直接解释它；值为0仍表示无错误。

示例：

```text
module_id = 2       // MemoryPool（静态内存池）
error_code = 1      // POOL_EXHAUSTED（内存池没有空闲块）
```

## 模块编号

| module_id | 英文名称 | 中文说明 |
|---:|---|---|
| 0 | Invalid | 无效或未指定模块 |
| 1 | System | 系统公共模块 |
| 2 | MemoryPool | 静态内存池模块 |
| 3 | Transport | SPI 可靠传输模块 |
| 4 | Router | Topic 路由和校验模块 |
| 5 | Sensor | 传感器模块 |
| 6 | OTA | 固件接收和写入模块 |
| 7 | Bootloader | STM32 启动、试运行和回滚模块 |

## System（module_id = 1）

| error_code | 英文名称 | 中文说明 | 典型触发条件 |
|---:|---|---|---|
| 1 | `SYS_INVALID_ARGUMENT` | 参数无效 | 要求有效地址时传入 `NULL`，或参数组合不合法 |
| 2 | `SYS_BUSY` | 系统正忙 | 已有任务执行中，暂时不能接受同类新任务 |
| 3 | `SYS_INTERNAL_ERROR` | 系统内部错误 | 状态机进入未定义状态等内部逻辑异常 |

## MemoryPool（module_id = 2）

| error_code | 英文名称 | 中文说明 | 典型触发条件 |
|---:|---|---|---|
| 1 | `POOL_EXHAUSTED` | 内存池没有空闲块 | 所有静态块都已占用，新的申请无法满足 |
| 2 | `DOUBLE_RELEASE` | 重复释放 | 同一个内存块被释放两次 |
| 3 | `INVALID_HANDLE` | 内存块句柄无效或已过期 | 使用越界、已释放或不属于该内存池的句柄 |

## Transport（module_id = 3）

| error_code | 英文名称 | 中文说明 | 典型触发条件 |
|---:|---|---|---|
| 1 | `CRC_MISMATCH` | 帧 CRC 校验失败 | 业务帧 CRC 与本地重新计算的结果不一致 |
| 2 | `ACK_TIMEOUT` | 等待 ACK 超时 | Reliable 消息在规定时间内没有收到确认 |
| 3 | `FRAME_LENGTH_INVALID` | 传输帧长度非法 | 帧声明长度超过上限，或小于协议最小长度 |
| 4 | `PROTOCOL_MAGIC_INVALID` | 协议标识错误 | 业务帧开头不是固定字节 `0x4D 0x50` |
| 5 | `PROTOCOL_VERSION_UNSUPPORTED` | 不支持该协议版本 | `version` 不是当前支持的版本 `1` |
| 6 | `MESSAGE_TYPE_UNSUPPORTED` | 不支持该消息类型 | `message_type` 不是 v1 支持的 `PUBLISH` |
| 7 | `FLAGS_UNSUPPORTED` | 包含不支持的标志位 | v1 收到非零 `flags` |
| 8 | `LINK_HEADER_CRC_MISMATCH` | 链路头 CRC 校验失败 | 固定24字节链路头的 CRC 不一致 |
| 9 | `LINK_HEADER_FIELD_INVALID` | 链路头字段组合非法 | flags、长度或序号字段互相矛盾 |
| 10 | `LINK_SESSION_MISMATCH` | 链路会话编号不一致 | 正常通信时收到非当前 `session_id` |
| 11 | `SEQUENCE_INVALID` | 可靠消息序号非法 | 序号既不是下一新序号，也不是可识别的重复序号 |
| 12 | `RETRY_EXHAUSTED` | 重传次数耗尽 | 超过最大重传次数仍未收到确认 |
| 13 | `READY_TIMEOUT` | 等待 STM32 READY超时 | Linux请求下一阶段后，STM32未在规定时间内准备好DMA |
| 14 | `SPI_PHASE_TIMEOUT` | SPI阶段传输超时 | 链路头或业务帧交换开始后未在规定时间内完成 |

## Router（module_id = 4）

| error_code | 英文名称 | 中文说明 | 典型触发条件 |
|---:|---|---|---|
| 1 | `UNKNOWN_TOPIC` | Topic 不存在 | `topic_id` 未在 Topic 表中注册 |
| 2 | `DIRECTION_DENIED` | Topic 方向不允许 | 消息方向与 Topic 表规定的方向不一致 |
| 3 | `PAYLOAD_LENGTH_INVALID` | Payload 长度非法 | Payload 字节数不符合该 Topic 的规定 |
| 4 | `PAYLOAD_VALUE_INVALID` | Payload 数值非法 | 长度正确，但枚举值或数值范围不符合规定 |

Router 的检查顺序为：Topic 是否存在、方向是否正确、长度是否正确、数值是否合法。

## Sensor（module_id = 5）

| error_code | 英文名称 | 中文说明 | 典型触发条件 |
|---:|---|---|---|
| 1 | `SENSOR_READ_FAILED` | 传感器读取失败 | 驱动或传感器总线直接返回读取错误 |
| 2 | `SENSOR_OUT_OF_RANGE` | 传感器数值超出范围 | 成功读到数值，但超过 Topic 表允许的范围 |
| 3 | `SENSOR_TIMEOUT` | 等待传感器完成超时 | 测量已经启动，但规定时间内没有完成 |

## OTA日志预留码（log/error，module_id = 6）

| error_code | 英文名称 | 中文说明 | 典型触发条件 |
|---:|---|---|---|
| 1 | `OTA_SESSION_MISMATCH` | OTA 会话编号不一致 | `ota/data` 的 `session_id` 与当前 OTA 会话不同 |
| 2 | `OTA_IMAGE_CRC_MISMATCH` | 完整固件 CRC32 校验失败 | 接收完成后计算出的固件 CRC32 与声明值不同 |
| 3 | `OTA_IMAGE_TOO_LARGE` | 固件超过目标分区容量 | `image_size` 大于 App B 分区容量 |
| 4 | `OTA_OFFSET_INVALID` | 固件数据块偏移非法 | 数据块 `offset` 不符合当前预期位置或越界 |
| 5 | `OTA_FLASH_WRITE_FAILED` | 写入 Flash 失败 | 擦除、地址对齐或 Flash 编程操作失败 |
| 6 | `OTA_VERSION_REJECTED` | 固件版本被升级策略拒绝 | 例如项目禁止降级，但新固件版本更旧 |

发生OTA错误时停止或拒绝对应操作。P5使用下列ota/status业务码回复Failed；不完整备用槽不提交待试运行记录，未匹配的请求不会取消其他活动会话。上面的log/error预留编号保持原义，当前接收器未把这些错误另外发送为log/error。

## ota/status业务结果（P5，2026-11-11）

本表与 `include/mps_ota.h` 一致，编号由Topic本身确定命名空间。

| error_code | 源码名称 | 含义 |
|---:|---|---|
| 0 | 无 | 操作没有错误 |
| 1 | `MPS_OTA_ERROR_SESSION` | 没有匹配的活动会话 |
| 2 | `MPS_OTA_ERROR_ARGUMENT` | 字段、长度或数据块不合法 |
| 3 | `MPS_OTA_ERROR_BUSY` | 活动升级、待试运行或待复位决定尚未结束 |
| 4 | `MPS_OTA_ERROR_VERSION` | 新版本不高于已确认版本 |
| 5 | `MPS_OTA_ERROR_FLASH` | 擦除或写入的读回检查失败 |
| 6 | `MPS_OTA_ERROR_CRC` | 完整固件CRC32不一致 |
| 7 | `MPS_OTA_ERROR_VECTORS` | 启动向量不合法 |
| 8 | `MPS_OTA_ERROR_RECORD` | 启动记录加载、提交或读回失败 |
| 9 | `MPS_OTA_ERROR_TIMEOUT` | 接收会话30秒无活动超时 |
| 10 | `MPS_OTA_ERROR_STATE` | 运行槽、连续偏移或接收进度不符合要求 |

Failed状态的错误码必须非0。编号0的非法请求无法关联合法会话，直接拒绝；链路或业务帧本身无效也可能在进入接收器前被拒绝。其他合法会话的失败回复使用请求编号，字节数为0，不冒用当前升级进度。

## Bootloader（module_id = 7）

| error_code | 英文名称 | 中文说明 | 典型触发条件 |
|---:|---|---|---|
| 1 | `BOOT_NO_VALID_SLOT` | 没有可启动的有效固件 | App A 和 App B 都未通过有效性检查 |
| 2 | `BOOT_TRIAL_FAILED` | 新固件试运行失败 | App B 启动后未在规定条件下确认成功，或反复复位 |
| 3 | `BOOT_ROLLBACK_FAILED` | 回滚旧固件失败 | 决定返回 App A，但 App A 也无法通过检查或启动 |

Bootloader 是 STM32 Flash 中上电后最先运行的程序，不是 Linux 程序。Linux 负责发送固件；STM32 OTA 模块负责接收和写入；Bootloader 负责检查、选择、试运行和回滚固件。

## 使用示例

STM32 发现温度传感器读取失败，通过 `log/error` 上报：

```text
module_id = 5       // Sensor（传感器）
error_code = 1      // SENSOR_READ_FAILED（传感器读取失败）
severity = 2        // Error（错误）
```

线路上只需要传输数字。Linux 收到后，根据同一份错误码表把数字翻译为英文名称和中文说明。
