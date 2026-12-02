#ifndef MPS_SENSOR_H
#define MPS_SENSOR_H

#include "stm32f4xx_hal.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct
{
  ADC_HandleTypeDef *adc;   //ADC1句柄地址，由Sensor任务独占操作
  _Alignas(4) uint16_t raw[2]; //DMA结果：温度通道、Vrefint通道；放在普通SRAM
  volatile bool dma_done;  //DMA完整传输两个采样值后的完成事件
  volatile bool adc_error; //ADC或DMA错误事件
} mps_sensor_t;             //一次温度采集的上下文

//调度器启动前绑定ADC句柄并清零状态，不启动转换。
void mps_sensor_init(mps_sensor_t *sensor, ADC_HandleTypeDef *adc);

//启动一次双通道DMA采集；成功只表示已启动，上一轮须先完成并停止ADC DMA。
bool mps_sensor_start(mps_sensor_t *sensor);

//ADC完成回调仅记录事件；不在ISR中换算温度或发布消息。
void mps_sensor_on_adc_complete(mps_sensor_t *sensor);

//ADC错误回调仅记录事件，后续由Sensor任务停止采集并处理错误。
void mps_sensor_on_adc_error(mps_sensor_t *sensor);

//DMA完成且无错误时，按出厂校准值换算芯片温度，输出单位为0.001℃。
//失败不修改输出；只由Sensor任务调用，读取期间禁止启动下一轮DMA。
bool mps_sensor_get_temperature(mps_sensor_t *sensor, int32_t *out_temperature);

#endif
