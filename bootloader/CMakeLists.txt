cmake_minimum_required(VERSION 3.16)

project(mps_bootloader LANGUAGES C ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(MCU_FLAGS -mcpu=cortex-m4 -mthumb)
set(BOOT_LINKER_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/stm32f407_bootloader.ld")
set(STM32_HAL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../micro_stm32/Drivers/STM32F4xx_HAL_Driver")

# STM32F407单Bank分支不使用厂商接口中的Banks参数；仅对该厂商文件关闭此项警告。
set_source_files_properties(${STM32_HAL_DIR}/Src/stm32f4xx_hal_flash_ex.c PROPERTIES
    COMPILE_OPTIONS "-Wno-unused-parameter"
)

add_executable(mps_bootloader
    src/main.c
    src/mps_boot.c
    src/mps_boot_flash.c
    src/mps_boot_hal.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../platform/stm32_flash/mps_boot_storage.c
    ${STM32_HAL_DIR}/Src/stm32f4xx_hal.c
    ${STM32_HAL_DIR}/Src/stm32f4xx_hal_cortex.c
    ${STM32_HAL_DIR}/Src/stm32f4xx_hal_flash.c
    ${STM32_HAL_DIR}/Src/stm32f4xx_hal_flash_ex.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../micro_stm32/Core/Src/system_stm32f4xx.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/mps_image.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/mps_crc32.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/mps_boot_record.c
    startup_stm32f407xx.s
)

target_include_directories(mps_bootloader PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
)

target_include_directories(mps_bootloader SYSTEM PRIVATE
    ${STM32_HAL_DIR}/Inc
    ${STM32_HAL_DIR}/Inc/Legacy
    ${CMAKE_CURRENT_SOURCE_DIR}/../micro_stm32/Drivers/CMSIS/Include
    ${CMAKE_CURRENT_SOURCE_DIR}/../micro_stm32/Drivers/CMSIS/Device/ST/STM32F4xx/Include
)

target_compile_definitions(mps_bootloader PRIVATE
    USE_HAL_DRIVER
    STM32F407xx
)

target_link_libraries(mps_bootloader PRIVATE
    c
    gcc
)

target_compile_options(mps_bootloader PRIVATE
    ${MCU_FLAGS}
    -ffreestanding
    -ffunction-sections
    -fdata-sections
    -Wall -Wextra -Wpedantic -Werror
)

target_link_options(mps_bootloader PRIVATE
    ${MCU_FLAGS}
    -nostdlib
    -Wl,-z,noexecstack
    -Wl,--gc-sections
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/mps_bootloader.map
    -T${BOOT_LINKER_SCRIPT}
)

set_target_properties(mps_bootloader PROPERTIES
    SUFFIX ".elf"
    LINK_DEPENDS "${BOOT_LINKER_SCRIPT}"
)

add_custom_command(TARGET mps_bootloader POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary
            $<TARGET_FILE:mps_bootloader>
            ${CMAKE_CURRENT_BINARY_DIR}/mps_bootloader.bin
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:mps_bootloader>
    COMMENT "生成Bootloader二进制并显示占用"
)
