cmake_minimum_required(VERSION 3.16)

project(micro_stm32_minimal LANGUAGES C ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(MCU_FLAGS
    -mcpu=cortex-m4
    -mthumb
)

add_executable(stm32_minimal
    src/main.c
    startup_stm32f407xx.s
)

target_compile_options(stm32_minimal PRIVATE
    ${MCU_FLAGS}
    -ffreestanding
    -ffunction-sections
    -fdata-sections
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)

target_link_options(stm32_minimal PRIVATE
    ${MCU_FLAGS}
    -nostdlib
    -Wl,--gc-sections
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/stm32_minimal.map
    -T${CMAKE_CURRENT_SOURCE_DIR}/stm32f407_minimal.ld
)

set_target_properties(stm32_minimal PROPERTIES SUFFIX ".elf")

add_custom_command(TARGET stm32_minimal POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary
            $<TARGET_FILE:stm32_minimal>
            ${CMAKE_CURRENT_BINARY_DIR}/stm32_minimal.bin
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:stm32_minimal>
    COMMENT "生成STM32最小固件 .bin 并显示占用"
)
