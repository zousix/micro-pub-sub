# Phase 0 双端最小交叉编译工程

## STM32F407VET6

当前目标芯片为 STM32F407VET6：片内 Flash 容量为 512 KiB。最小工程链接脚本已按该容量限制 `FLASH` 区域，不能按 1 MiB 型号使用。

依赖GNU Arm Embedded Toolchain：

```bash
arm-none-eabi-gcc --version
arm-none-eabi-objcopy --version
```

构建：

```bash
cmake -S platform/stm32_minimal -B build-stm32 \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchains/arm-none-eabi.cmake"
cmake --build build-stm32 --verbose
```

预期产物：

```text
build-stm32/stm32_minimal.elf
build-stm32/stm32_minimal.bin
build-stm32/stm32_minimal.map
```

这个工程只验证Cortex-M4启动、链接和二进制生成，不包含HAL、FreeRTOS、时钟或板级LED。最终App A/App B与Bootloader必须在 512 KiB 总 Flash 内重新规划并使用各自分区链接脚本，不能直接复用这里的Flash起始地址。

## i.MX6ULL Linux

i.MX6ULL通常使用32位ARM hard-float工具链：

```bash
arm-linux-gnueabihf-gcc --version
```

构建：

```bash
cmake -S platform/linux_minimal -B build-linux-arm \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchains/arm-linux-gnueabihf.cmake"
cmake --build build-linux-arm --verbose
file build-linux-arm/linux_minimal
```

把程序复制到目标板并运行：

```bash
scp build-linux-arm/linux_minimal root@<目标板IP>:/tmp/
ssh root@<目标板IP> /tmp/linux_minimal
```

预期输出：

```text
Micro-PubSub Linux host minimal build
```

成功交叉编译只证明架构和工具链可用；复制到真实i.MX6ULL并运行后，才能完成Phase 0目标板验收。
