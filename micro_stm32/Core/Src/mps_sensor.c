#include "mps_sensor.h"
#include "stm32f4xx_ll_adc.h"

#include <stddef.h>
#include <string.h>

//初始化只清零采集上下文，随后保存CubeMX创建的ADC句柄地址。
void mps_sensor_init(mps_sensor_t *sensor, ADC_HandleTypeDef *adc)
{
  if (sensor == NULL || adc == NULL) return;

  memset(sensor, 0, sizeof(*sensor));
  sensor->adc = adc;
}

//复用两项静态DMA缓冲区；每个采样值由Half Word配置决定为16位。
bool mps_sensor_start(mps_sensor_t *sensor)
{
  if (sensor == NULL || sensor->adc == NULL) return false;

  sensor->dma_done = false;
  sensor->adc_error = false;

  if (HAL_ADC_Start_DMA(sensor->adc, (uint32_t *)sensor->raw, 2) != HAL_OK)
  {
    sensor->adc_error = true;
    return false;
  }

  return true;
}

//两次DMA写入完成后，任务才可以读取raw数组。
void mps_sensor_on_adc_complete(mps_sensor_t *sensor)
{
  if (sensor == NULL) return;

  sensor->dma_done = true;
}

//只记录错误，不在中断里停止DMA、换算温度或访问Router。
void mps_sensor_on_adc_error(mps_sensor_t *sensor)
{
  if (sensor == NULL) return;

  sensor->adc_error = true;
}

//先修正到出厂3.3V参考条件，再用30℃/110℃两个校准点线性换算。
bool mps_sensor_get_temperature(mps_sensor_t *sensor, int32_t *out_temperature)
{
  uint16_t raw_temperature; //本轮温度通道ADC读数
  uint16_t raw_vref;        //本轮Vrefint通道ADC读数
  uint16_t vref_cal;        //出厂3.3V参考条件下的Vrefint校准读数
  uint16_t temperature_cal1; //出厂30℃的温度通道校准读数
  uint16_t temperature_cal2; //出厂110℃的温度通道校准读数
  int64_t corrected_raw;   //修正到出厂参考电压后的温度通道读数
  int64_t temperature;     //0.001℃单位的换算结果；使用64位中间值防止乘法溢出

  if (sensor == NULL || sensor->adc == NULL || out_temperature == NULL) return false;
  if (!sensor->dma_done || sensor->adc_error) return false;

  raw_temperature = sensor->raw[0];
  raw_vref = sensor->raw[1];
  if (raw_temperature > 4095 || raw_vref == 0 || raw_vref > 4095) return false;

  vref_cal = *VREFINT_CAL_ADDR;
  temperature_cal1 = *TEMPSENSOR_CAL1_ADDR;
  temperature_cal2 = *TEMPSENSOR_CAL2_ADDR;
  if (vref_cal == 0 || vref_cal > 4095) return false;
  if (temperature_cal1 == 0 || temperature_cal2 > 4095 || temperature_cal2 <= temperature_cal1) return false;

  corrected_raw = (int64_t)raw_temperature * vref_cal / raw_vref;
  temperature = (int64_t)TEMPSENSOR_CAL1_TEMP * 1000;
  temperature += (corrected_raw - temperature_cal1) * (TEMPSENSOR_CAL2_TEMP - TEMPSENSOR_CAL1_TEMP) * 1000 / (temperature_cal2 - temperature_cal1);

  //遵循sensor/temperature目录范围；无效数据不伪造、不截断成合法温度。
  if (temperature < -40000 || temperature > 125000) return false;

  *out_temperature = (int32_t)temperature;
  return true;
}
