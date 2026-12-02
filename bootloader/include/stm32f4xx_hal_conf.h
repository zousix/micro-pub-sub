#ifndef STM32F4XX_HAL_CONF_H
#define STM32F4XX_HAL_CONF_H

//Bootloader独立HAL配置，不使用App中的ADC、SPI、TIM或FreeRTOS配置。
#define HAL_MODULE_ENABLED
#define HAL_FLASH_MODULE_ENABLED
#define HAL_CORTEX_MODULE_ENABLED
#define HAL_RCC_MODULE_ENABLED

#define HSE_VALUE 8000000U //系统时钟源码所需的外部晶振标称值；本工程不启动HSE。
#define HSI_VALUE 16000000U //Bootloader沿用复位后的16 MHz HSI。
#define HSE_STARTUP_TIMEOUT 100U
#define LSE_VALUE 32768U
#define LSI_VALUE 32000U
#define LSE_STARTUP_TIMEOUT 5000U
#define EXTERNAL_CLOCK_VALUE 12288000U
#define VDD_VALUE 3300U
#define TICK_INT_PRIORITY 15U //HAL SysTick优先级。
#define USE_RTOS 0U
#define PREFETCH_ENABLE 0U
#define INSTRUCTION_CACHE_ENABLE 0U
#define DATA_CACHE_ENABLE 0U

#include "stm32f4xx_hal_rcc.h"
#include "stm32f4xx_hal_flash.h"
#include "stm32f4xx_hal_cortex.h"

#define assert_param(expr) ((void)0U)

#endif
