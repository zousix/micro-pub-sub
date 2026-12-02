# Micro-PubSub 系统分层与任务/线程分工（Phase 0）

## 1. 设计原则

- Linux SoC 是 SPI Master，STM32F407 是 SPI Slave。
- 每一端只有一个 Transport Task/Thread 可以操作 SPI 和握手 GPIO。
- 业务任务只发布或订阅 Topic，不直接调用 SPI、DMA 或 GPIO。
- Router 串行检查 Topic、方向、Payload 和分发关系。
- 中断和 DMA 回调只记录事件并唤醒任务，不执行路由或业务逻辑。
- 消息成功移交队列后，发布者不得继续修改该消息。

## 2. 系统分层

```text
业务层       Control / Sensor / OTA / Log / Linux Application
                         |
中间件层     Topic Router / QoS Queue / Retain / Static Pool
                         |
可靠传输层   Link Header / CRC / Seq / ACK / Retry / Recovery
                         |
BSP/驱动层   STM32 SPI DMA + GPIO / Linux spidev + libgpiod
```

各层边界：

- 业务层决定“做什么”；
- Router 决定“消息是否合法、交给谁”；
- Transport 保证“消息可靠送达”；
- BSP/驱动层只负责搬运字节和控制硬件。

## 3. STM32 FreeRTOS 任务

### 3.1 Transport Task（传输任务）

职责：

- 独占 SPI Slave、TX/RX DMA、READY 和链路状态；
- 交换链路头和业务帧；
- 检查链路 CRC、序号、ACK，执行重传、去重和恢复；
- 从发送队列取得消息，收到匹配 ACK 后释放 Reliable 消息；
- 把合法接收消息移交 Router RX 队列。

禁止：直接控制 LED、读取温度、写 OTA Flash 或执行订阅回调。

### 3.2 Router Task（路由任务）

职责：

- 串行查询 Topic 目录；
- 检查方向、Payload 长度和值；
- 按 QoS 选择发送队列和满队列策略；
- 更新 Retained Message；
- 把接收消息移交 Control、Sensor、OTA 或 Log 队列。

禁止：直接操作 SPI、DMA、GPIO 或 Flash。

### 3.3 Control Task（控制任务）

职责：

- 订阅 `control/led`；
- 调用 BSP 修改 LED GPIO；
- 操作成功后发布实际状态 `state/led`。

传输 ACK 只表示命令已提交；`state/led` 才表示 LED 的实际状态。

### 3.4 Sensor Task（传感器任务）

职责：

- 周期读取温度传感器；
- 检查初始化和读取错误；
- 按 `int32_t`、0.001 ℃单位发布 `sensor/temperature`。

读取失败时发布结构化错误，不发布伪造温度。

### 3.5 OTA Task（固件升级任务）

职责：

- 处理 `ota/start`、`ota/data`、`ota/end` 和 `ota/cancel`；
- 擦除并写入非活动 App 槽；
- 检查 session、offset、范围、长度和完整镜像 CRC；
- 掉电安全地更新 Boot Metadata；
- 发布 `ota/status`。

OTA Task 不选择启动槽。复位后的镜像检查、选择和回滚由 Bootloader 负责。

### 3.6 Log Task（日志任务）

职责：

- 从日志队列批量取得记录；
- 输出串口日志或发布 `log/debug`、`log/error`；
- 维护日志丢弃计数。

Low 调试日志不得阻塞 Transport；Fatal/Error 不得无记录地丢失。

## 4. Linux 线程

### 4.1 SPI Thread（SPI传输线程）

职责：

- 独占 spidev、GPIO握手和 Linux 链路状态；
- 监听 READY，控制 DATA_PENDING、CLAIM 和 NSS；
- 交换链路头和业务帧；
- 处理 CRC、序号、ACK、重传、去重和恢复；
- 在 Router RX 队列和 SPI TX 队列之间移交消息。

其他 Linux 线程禁止直接访问 SPI 设备。

### 4.2 Router Thread（路由线程）

职责：

- 从业务发布队列和 SPI 接收队列取消息；
- 检查 Topic、方向、长度和值；
- 更新 Retain，并把消息放入目标业务队列或 SPI TX 队列。

### 4.3 Application Thread（业务线程）

职责：

- 接收并显示温度、LED状态、错误和启动状态；
- 把用户控制请求转换为 Topic 消息；
- 只依据 `state/led` 显示实际 LED 状态，不能把发送成功当成执行成功。

### 4.4 OTA Thread（OTA发送线程）

职责：

- 打开固件文件并取得大小、版本和整体 CRC；
- 创建非零 OTA session；
- 发送 `ota/start`，按最多248字节固件数据切块发送 `ota/data`；
- 发送 `ota/end` 或失败时发送 `ota/cancel`；
- 订阅 `ota/status` 并显示进度和最终结果。

OTA Thread 只发布消息，不直接调用 spidev。

## 5. 队列关系

```text
Linux发送：
Application/OTA -> publish_queue -> Linux Router
                -> qos_tx_queue -> Linux SPI -> STM32

STM32接收：
STM32 Transport -> router_rx_queue -> STM32 Router
                -> control_queue / ota_queue / log_queue

STM32发送：
Control/Sensor/OTA/Log -> publish_queue -> STM32 Router
                       -> qos_tx_queue -> STM32 Transport -> Linux

Linux接收：
Linux SPI -> router_rx_queue -> Linux Router
          -> application_queue / ota_status_queue / log_queue
```

队列只传消息句柄或小型描述符，不复制完整267字节业务帧。

## 6. 建议优先级

初始优先级从高到低：

```text
STM32 Transport
STM32 Router / Control / OTA
STM32 Sensor
STM32 Log
```

Linux 使用普通 POSIX 线程即可；正确性不能依赖实时调度优先级。SPI Thread 通过 GPIO事件和单调时钟超时保证有界等待。

最终优先级和栈大小必须依据板级测量调整，不能仅凭本文档宣称已经验证。
