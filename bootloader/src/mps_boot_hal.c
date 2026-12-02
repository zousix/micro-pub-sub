#include "stm32f4xx_hal.h"

//Bootloader自己的1ms SysTick；不使用App的TIM6时基。
void SysTick_Handler(void)
{
    HAL_IncTick();
}
