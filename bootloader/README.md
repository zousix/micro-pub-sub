# STM32F407VET6 Bootloader

P5 Bootloader从`0x08000000`启动，已完成真实App B升级后的启动、试运行记录和基本启动确认验证。当前状态与使用见 [P5说明](../docs/p5_ota.md)，本次实机证据见 [P5验证记录](../docs/p5_validation_2026-11-11.md)。

## 启动流程

```text
HAL_Init建立Bootloader自己的SysTick时基
→ 加载两个启动记录位置，选择有效且较新的记录
→ 两处均为空白时，校验预置App A并建立第一份记录
→ 无pending：校验confirmed镜像并跳转
→ pending未试过：校验候选，先提交trial_started=true，再跳转
→ pending已试过但未确认：校验confirmed，提交回退记录，再跳转旧App
```

无效/冲突记录、初始化或镜像校验失败时留在Bootloader，不自动覆盖损坏记录。候选校验失败目前也留在Bootloader，不能描述为所有失败均自动回退。应用确认由App的`mps_boot_confirm_running()`执行；Bootloader无法在跳转前替App证明运行健康。

## 文件职责

- `src/main.c`：启动记录加载、首次初始化、试运行、回退、已确认槽选择。
- `src/mps_boot.c`：镜像CRC32、向量和入口范围检查，跳转前清理中断、SysTick/NVIC及切换VTOR。
- `src/mps_boot_flash.c`：空白记录时的首次初始化。
- `src/mps_boot_hal.c`与`include/stm32f4xx_hal_conf.h`：最小HAL和1ms SysTick。
- `../platform/stm32_flash/mps_boot_storage.c`：App与Bootloader共用的记录擦写、读回、最后提交和加载。
- `../src/mps_boot_record.c`：64字节显式编码、解码、CRC及回绕序号选择；不依赖HAL。
- `startup_stm32f407xx.s`：向量表、data/bss和main入口，SysTick使用HAL时基处理。
- `stm32f407_bootloader.ld`：Flash限制32 KiB，普通RAM128 KiB，栈顶`0x20020000`。

## Flash布局

| 区域 | 起点 | 容量 | 扇区 |
|---|---|---:|---|
| Bootloader | `0x08000000` | 32 KiB | S0～S1 |
| 记录区0 | `0x08008000` | 16 KiB | S2 |
| 记录区1 | `0x0800C000` | 16 KiB | S3 |
| 预留 | `0x08010000` | 64 KiB | S4 |
| App A | `0x08020000` | 128 KiB | S5 |
| App B | `0x08040000` | 128 KiB | S6 |
| 预留 | `0x08060000` | 128 KiB | S7 |

App必须按所在槽链接。`mps_boot_jump(base)`读取`base+4`保存的带Thumb标记的Reset_Handler指针，切换VTOR后调用；App现有启动文件的第一条指令重设MSP，因此不在普通C函数中改MSP后继续访问原栈。该跳转契约依赖当前启动文件，不能随意替换启动文件而忽略栈初始化。

## 构建与首次烧录

在项目根目录：

```sh
cmake -S bootloader -B build-bootloader \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchains/arm-none-eabi.cmake"
cmake --build build-bootloader --parallel
```

生成`mps_bootloader.elf/bin/map`。首次初始化使用`src/main.c`的`app_a_info`；重新生成A后必须同步大小、CRC32和版本。最新验证产物的A为54836字节、CRC32 `CA984667`、初始版本2；B为54836字节、CRC32 `BD0D2B39`，通过OTA登记为版本3。这些值只对应本次构建，后续编译不可硬套。

烧录前保留整片Flash备份；不要在正常OTA中清空两个记录区。2026-11-11为安装配套固件先做完整备份、清空旧元数据，再由Bootloader验证A并初始化；随后通过真实OTA形成seq2待试运行、seq3已试运行、seq4 B已确认。

掉电一致性设计不等于完成实机断电验收；看门狗、签名和全部故障恢复尚未验收。
