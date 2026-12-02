# Micro-PubSub 消息所有权与生命周期（Phase 0）

## 1. 核心规则

1. STM32稳态运行不使用 `malloc/free`，消息来自静态内存池。
2. 队列传递句柄，不传裸指针，不复制完整消息。
3. 新分配消息的引用计数为1，当前调用者拥有这一引用。
4. 成功移交队列后，发送者不得继续修改或释放已移交的引用。
5. 发布后的共享消息只读；需要修改时创建新消息。
6. 每取得一个共享使用权必须 `retain` 一次，每结束一个使用权必须 `release` 一次。
7. 引用计数降为0时，内存池回收消息块。
8. 任一入队或分发失败路径必须回滚已经取得的引用。

## 2. 句柄模型

建议句柄包含：

```text
index       内存池块编号
generation  该块的使用代数
```

示例：

```text
handle = { index=3, generation=5 }
```

第3号块释放并再次分配后，generation变为6。旧的 `{3,5}` 必须被拒绝，避免释放后使用和重复释放。

句柄解析前必须检查：

- index是否越界；
- 块是否处于占用状态；
- generation是否匹配；
- 引用计数是否非零。

## 3. 发送生命周期

```text
FREE
  -> PRODUCER                 生产者分配并填充，ref=1
  -> ROUTER_PUBLISH_QUEUE     成功入队后移交
  -> QOS_TX_QUEUE             Router检查并选择QoS
  -> TRANSPORT_PENDING        Reliable消息等待ACK
  -> FREE                     收到匹配ACK后release到0
```

Best Effort消息在线路阶段完成后即可释放。Reliable消息必须保留完整帧到收到匹配ACK，供同序号重传使用。

## 4. 接收生命周期

```text
FREE
  -> TRANSPORT_RX             Transport分配并完成接收
  -> ROUTER_RX_QUEUE          CRC、序号和去重通过后移交
  -> ROUTER                   检查Topic、方向、长度和值
  -> SUBSCRIBER_QUEUE(S)      分发给一个或多个订阅者
  -> FREE                     最后一个订阅者release到0
```

坏CRC、错误长度、未知Topic或重复Reliable消息不得进入订阅者队列。重复Reliable消息只重新发送ACK。

## 5. 多订阅者引用计数

假设Router当前持有一条消息：

```text
Router引用：1
```

成功交给Application和Log两个订阅者后：

```text
Application引用：1
Log引用：1
Router释放自己的引用
最终ref_count：2
```

两个订阅者分别处理完成并 `release`；第二次 `release` 使计数降到0并回收。

推荐模式：

```c
message_retain(handle);
if (!queue_push(subscriber_queue, handle)) {
    message_release(handle); /* 入队失败，撤销刚取得的引用 */
}
```

引用计数修改必须使用短临界区或原子操作保护。临界区内禁止等待队列、打印、Flash操作或SPI传输。

## 6. Retain所有权

Retain表为最后状态单独持有一个引用：

```text
新状态到达
-> retain新消息
-> 原子替换Retain槽
-> release旧消息
```

新订阅者回放Retain时，再为订阅者取得一个引用。Retain替换和订阅回放并发时不得暴露半更新句柄。

当前Retain Topic：

- `state/led`；
- `sensor/temperature`；
- `system/fault`；
- `ota/status`；
- `system/boot`。

## 7. 队列满和背压

| 消息类别 | 满队列策略 |
|---|---|
| ACK、链路控制 | 使用独立状态/预留资源，禁止被日志挤占 |
| `control/led` | 短时等待或明确返回失败，禁止静默丢弃 |
| `ota/start/data/end/cancel` | 停止产生后续块并背压，禁止静默丢弃 |
| 状态和温度 | 保留最新值，可替换尚未消费的旧状态 |
| `log/error` | 尽量保留；失败必须增加丢弃计数和故障统计 |
| `log/debug` | 可丢弃、降采样或丢弃最旧，并增加计数 |

队列满表示停止继续加入，不表示停止消费。下游继续取消息，出现空位后上游再恢复。

## 8. 必须记录的统计

- 当前占用块数和历史峰值；
- 分配失败次数；
- retain/release失败次数；
- 陈旧句柄、重复释放和非法释放次数；
- 各QoS队列当前深度、峰值和丢弃次数；
- Retain替换次数。

## 9. 必测场景

- 分配、移交、ACK、释放的正常发送生命周期；
- CRC失败接收路径无引用泄漏；
- 两个订阅者按不同顺序释放；
- 一个订阅者入队失败时正确回滚引用；
- Retain替换后旧消息被正确释放；
- 使用旧generation句柄被拒绝；
- 重复释放被拒绝且不破坏空闲链表；
- 内存池耗尽时关键消息得到明确失败；
- 日志洪峰不能耗尽控制和ACK所需资源。
