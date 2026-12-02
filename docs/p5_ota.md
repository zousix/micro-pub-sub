# P5 A/B OTA使用与实现

2026-11-11已完成一次真实双板正常升级。当前STM32运行App B版本3，已完成当前实现的基本启动确认；这不等于断电、所有故障或长稳验收已完成。证据见 [P5验证记录](p5_validation_2026-11-11.md)。

## 分区

STM32F407VET6使用512 KiB内部Flash，A/B各128 KiB。记录区索引0/1不是App A/B，也不是硬件Sector 0/1。

| 用途 | 起点 | 容量 | 扇区 |
|---|---|---:|---|
| Bootloader | `0x08000000` | 32 KiB | S0～S1 |
| 启动记录区0 | `0x08008000` | 16 KiB | S2 |
| 启动记录区1 | `0x0800C000` | 16 KiB | S3 |
| 预留 | `0x08010000` | 64 KiB | S4 |
| App A | `0x08020000` | 128 KiB | S5 |
| App B | `0x08040000` | 128 KiB | S6 |
| 预留 | `0x08060000` | 128 KiB | S7 |

## 发送入口

```sh
mps_linux_app --ota 固件.bin 版本号 升级编号
```

版本号和升级编号是非0的32位十进制整数。版本必须高于当前已确认版本，每次升级使用新的编号；编号是OTA业务编号，与SPI链路会话编号、启动记录sequence不同。相对路径以启动程序时所在目录为准。文件大小及CRC32由Linux读取原始bin计算，不需要手填。

STM32按当前运行槽选择另一个槽，Linux不发送任意Flash目标地址。bin必须按目标槽地址链接：运行A时发B镜像，运行B时发A镜像；仅改文件名或把A镜像搬到B不能得到正确入口。

本次已执行的历史命令为：

```sh
/tmp/mps-p5-20261111/mps_linux_app --ota /tmp/mps-p5-20261111/app_b.bin 3 2026111103
```

当前已经是B版本3，重复此命令会被版本策略拒绝。下一次升级可以准备按A地址链接的镜像，使用版本4及新的编号；确认文件正确后再执行，不把以下示例当作自动授权烧录：

```sh
scp build-p5-final-20261111/app/app_a.bin imx6ull:/tmp/mps-p5-20261111/app_a.bin
ssh imx6ull '/tmp/mps-p5-20261111/mps_linux_app --ota /tmp/mps-p5-20261111/app_a.bin 4 2026111104'
```

`/tmp`部署文件及本地`build-*`目录不进入Git，设备重启或清理目录后需重新部署。无参数启动仍执行LED/温度/日志业务。

## 正常流程与变量

```text
Application打开bin，计算image_size和image_crc32
→ publish_start（16字节：编号、大小、CRC32、版本）
→ wait_ready
→ publish_file_chunk（最多248字节正文）
→ wait_progress（编号匹配、Receiving、received_size精确匹配）
→ 成功后offset推进，循环到image_size
→ publish_end（4字节编号）
→ wait_success（Success、100%、无错误、完整字节数）
→ SPI下一事务发出Success的ACK
→ Linux正常清理退出，STM32复位
→ Bootloader校验候选槽并先保存trial_started=true
→ 进入候选App，基本启动确认后保存新confirmed_slot
```

STM32的`ota.received_size`只在一块写入并读回成功后累加；Linux的`offset`只在业务进度确认后累加。消息入队或链路ACK都不等于Flash已经写入。Receiving达到100%仍要等待end校验和记录提交，Success也不等于新App已完成健康确认。

两个记录区保存同一格式的新旧副本。64字节记录采用小端编码，CRC32覆盖前56字节，偏移56保存记录CRC，偏移60保存最终提交标记。写入器先写前60字节并读回，再将提交标记从`0xFFFFFFFF`编程成0。每次状态决定写另一区，`sequence`递增；选择检查回绕和冲突，不直接按固件版本选择记录。固件正文与启动记录CRC的覆盖范围不同。

## 取消、错误和退出

- 接收阶段Ctrl+C或SIGTERM先请求取消；匹配的cancel使STM32结束RAM会话，回复Canceled，不擦除当前App、不提交半份固件。第二次退出信号可强制结束。
- end已发起后，等待最终结果，不尝试撤销可能已经提交的启动决定。Linux分别等Application结果和SPI终态ACK完成，避免把预期复位当成通信失败。
- Linux未知中断会在链路仍可用时尝试取消并等待确认；明确的Failed保留原始错误。无法确认取消或end超时时，不能把结果报告为成功。
- STM32同一活动会话30秒无数据活动时结束接收并尝试回复Failed；链路重新建立时丢弃旧接收引用和未完成会话。已提交的升级决定保留，并重发Success。
- 状态队列暂满时保存12字节待发Payload，下轮先重试，不重复擦除、编程或提交记录。
- Failed错误码见 [错误码表](error_codes.md)。0编号或进入业务层之前就无效的帧可能直接被拒绝。
- OTA模式GPIO握手等待5秒，普通模式100ms；业务状态每次最多等待5秒。SPI/Flash只由Transport任务在无活动SPI DMA且CLAIM释放的窗口操作，HAL时基中断保持可用。

## 构建

Linux使用现有工具链；不连接硬件也可完成编译：

```sh
cmake -S platform/linux_spi_test -B build-linux-spi-arm \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchains/arm-linux-gnueabihf.cmake"
cmake --build build-linux-spi-arm --target mps_linux_app --parallel
```

Bootloader：

```sh
cmake -S bootloader -B build-bootloader \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchains/arm-none-eabi.cmake"
cmake --build build-bootloader --parallel
```

STM32使用CubeIDE的Debug配置，链接`STM32F407VETX_APP_A.ld`；B使用`STM32F407VETX_APP_B.ld`单独链接。本次B复用同一批Debug对象，按B脚本重新链接。默认Debug仍是A，Release仍保留旧的起始地址配置，不能直接拿Release产物与Bootloader混烧。

首次工厂烧录需把Bootloader、正确链接的App A及配套启动记录状态一起准备。`bootloader/src/main.c`的初始A描述必须与实际bin的大小、CRC32和版本一致；它只用于两个记录位置均空白时的首次初始化。重新编译A后要同步该描述，不沿用旧校验值。已有有效记录时启动只读记录、校验、跳转，不每次擦写。

## 当前边界

- App基本确认放在Transport任务进入SPI处理前，确认HAL/RTOS已完成基本启动，不代表传感器、所有任务或长稳健康已验证。
- 未确认的试运行在下一次复位时回退；未实现看门狗自动复位，因此卡死不会自动触发回退。
- CRC只检测意外损坏，当前未实现固件签名认证。
- 已完成基本双区提交设计和软件验证；未做本次实机断电注入、所有Flash失败、全并发或长稳验证。
- 不配置Linux业务开机自启动，不执行用户排除的10,000帧压力测试。
