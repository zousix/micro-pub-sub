/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * File Name          : freertos.c
  * Description        : Code for freertos applications
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/
#include "FreeRTOS.h"
#include "task.h"
#include "main.h"
#include "cmsis_os.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

#include "mps_context.h"
#include "mps_transport_message.h"

#include "mps_control.h"
#include "mps_boot_confirm.h"
#include "mps_ota_receiver.h"

#include <stdio.h>

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
typedef StaticTask_t osStaticThreadDef_t;
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN Variables */

/* USER CODE END Variables */
/* Definitions for transportTask */
osThreadId_t transportTaskHandle;
uint32_t transportTaskBuffer[ 512 ];
osStaticThreadDef_t transportTaskControlBlock;
const osThreadAttr_t transportTask_attributes = {
  .name = "transportTask",
  .cb_mem = &transportTaskControlBlock,
  .cb_size = sizeof(transportTaskControlBlock),
  .stack_mem = &transportTaskBuffer[0],
  .stack_size = sizeof(transportTaskBuffer),
  .priority = (osPriority_t) osPriorityAboveNormal,
};
/* Definitions for routerTask */
osThreadId_t routerTaskHandle;
uint32_t routerTaskBuffer[ 384 ];
osStaticThreadDef_t routerTaskControlBlock;
const osThreadAttr_t routerTask_attributes = {
  .name = "routerTask",
  .cb_mem = &routerTaskControlBlock,
  .cb_size = sizeof(routerTaskControlBlock),
  .stack_mem = &routerTaskBuffer[0],
  .stack_size = sizeof(routerTaskBuffer),
  .priority = (osPriority_t) osPriorityNormal,
};
/* Definitions for controlTask */
osThreadId_t controlTaskHandle;
uint32_t controlTaskBuffer[ 256 ];
osStaticThreadDef_t controlTaskControlBlock;
const osThreadAttr_t controlTask_attributes = {
  .name = "controlTask",
  .cb_mem = &controlTaskControlBlock,
  .cb_size = sizeof(controlTaskControlBlock),
  .stack_mem = &controlTaskBuffer[0],
  .stack_size = sizeof(controlTaskBuffer),
  .priority = (osPriority_t) osPriorityNormal,
};
/* Definitions for sensorTask */
osThreadId_t sensorTaskHandle;
uint32_t sensorTaskBuffer[ 256 ];
osStaticThreadDef_t sensorTaskControlBlock;
const osThreadAttr_t sensorTask_attributes = {
  .name = "sensorTask",
  .cb_mem = &sensorTaskControlBlock,
  .cb_size = sizeof(sensorTaskControlBlock),
  .stack_mem = &sensorTaskBuffer[0],
  .stack_size = sizeof(sensorTaskBuffer),
  .priority = (osPriority_t) osPriorityBelowNormal,
};
/* Definitions for logTask */
osThreadId_t logTaskHandle;
uint32_t logTaskBuffer[ 256 ];
osStaticThreadDef_t logTaskControlBlock;
const osThreadAttr_t logTask_attributes = {
  .name = "logTask",
  .cb_mem = &logTaskControlBlock,
  .cb_size = sizeof(logTaskControlBlock),
  .stack_mem = &logTaskBuffer[0],
  .stack_size = sizeof(logTaskBuffer),
  .priority = (osPriority_t) osPriorityLow,
};

/* Private function prototypes -----------------------------------------------*/
/* USER CODE BEGIN FunctionPrototypes */

/* USER CODE END FunctionPrototypes */

void StartTransportTask(void *argument);
void StartRouterTask(void *argument);
void StartControlTask(void *argument);
void StartSensorTask(void *argument);
void StartLogTask(void *argument);

void MX_FREERTOS_Init(void); /* (MISRA C 2004 rule 8.1) */

/**
  * @brief  FreeRTOS initialization
  * @param  None
  * @retval None
  */
void MX_FREERTOS_Init(void) {
  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* USER CODE BEGIN RTOS_MUTEX */
  /* add mutexes, ... */
  /* USER CODE END RTOS_MUTEX */

  /* USER CODE BEGIN RTOS_SEMAPHORES */
  /* add semaphores, ... */
  /* USER CODE END RTOS_SEMAPHORES */

  /* USER CODE BEGIN RTOS_TIMERS */
  /* start timers, add new ones, ... */
  /* USER CODE END RTOS_TIMERS */

  /* USER CODE BEGIN RTOS_QUEUES */
  /* add queues, ... */
  /* USER CODE END RTOS_QUEUES */

  /* Create the thread(s) */
  /* creation of transportTask */
  transportTaskHandle = osThreadNew(StartTransportTask, NULL, &transportTask_attributes);

  /* creation of routerTask */
  routerTaskHandle = osThreadNew(StartRouterTask, NULL, &routerTask_attributes);

  /* creation of controlTask */
  controlTaskHandle = osThreadNew(StartControlTask, NULL, &controlTask_attributes);

  /* creation of sensorTask */
  sensorTaskHandle = osThreadNew(StartSensorTask, NULL, &sensorTask_attributes);

  /* creation of logTask */
  logTaskHandle = osThreadNew(StartLogTask, NULL, &logTask_attributes);

  /* USER CODE BEGIN RTOS_THREADS */
  //三个任务必须全部创建成功，再由main启动调度器。
  if (transportTaskHandle == NULL ||
      routerTaskHandle == NULL ||
      controlTaskHandle == NULL)
  {
    Error_Handler();
  }
  /* USER CODE END RTOS_THREADS */

  /* USER CODE BEGIN RTOS_EVENTS */
  /* add events, ... */
  /* USER CODE END RTOS_EVENTS */

}

/* USER CODE BEGIN Header_StartTransportTask */
/**
  * @brief  Function implementing the transportTask thread.
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_StartTransportTask */
void StartTransportTask(void *argument)
{
  /* USER CODE BEGIN StartTransportTask */
  extern const uint32_t g_pfnVectors[]; //启动文件定义的当前App向量表。
  uint32_t running_address = (uint32_t)(uintptr_t)g_pfnVectors; //取表本身的地址，判断当前运行A还是B。
  uint32_t replay_session_id = 0; //正在跟踪Retain回放状态的链路会话
  bool led_replay_done = false; //当前会话的state/led是否已处理
  bool temperature_replay_done = false; //当前会话的sensor/temperature是否已处理

  (void)argument;
  mps_ota_init(&mps_context.ota); //Transport任务持有唯一的OTA会话。

  //只确认基本启动成功；此时尚未推进SPI状态机，不在通信事务中擦写记录。
  if (!mps_boot_confirm_running())
  {
    Error_Handler();
  }

  for(;;)
  {
    mps_ota_receiver_expire(&mps_context.router, &mps_context.ota);
    //先在SPI空闲、无待确认发送且Linux未认领事务时处理一条OTA消息。
    if (mps_context.transport.state == MPS_TRANSPORT_IDLE &&
        mps_context.transport.pending_tx_seq == 0 &&
        HAL_GPIO_ReadPin(mps_context.transport.claim_port, mps_context.transport.claim_pin) == GPIO_PIN_RESET)
    {
      mps_ota_receiver_process(&mps_context.router, &mps_context.ota, running_address);
    }

    //唯一Transport任务推进链路，并在DMA缓冲区与Router队列之间移交消息。
    mps_transport_process(&mps_context.transport);
    mps_transport_handoff_received(&mps_context.transport, &mps_context.router);

    //session变化表示Linux订阅端重新加入，重置本会话的两项回放进度。
    if (replay_session_id != mps_context.transport.session_id)
    {
      mps_ota_receiver_reset_link(&mps_context.router, &mps_context.ota);
      replay_session_id = mps_context.transport.session_id;
      led_replay_done = false;
      temperature_replay_done = false;
    }

    //会话回显完成后各回放一次；队列暂满的Topic只重试自身，不重复另一项。
    if (mps_context.transport.session_id != 0 &&
        !mps_context.transport.session_echo_pending)
    {
      if (!led_replay_done)
      {
        led_replay_done = mps_router_replay_retained(&mps_context.router, 0x0002);
      }
      if (!temperature_replay_done)
      {
        temperature_replay_done = mps_router_replay_retained(&mps_context.router, 0x0003);
      }
    }

    mps_transport_handoff_tx(&mps_context.transport, &mps_context.router, &mps_context.ota);

    //等待一个RTOS节拍，让Router和Control任务获得运行机会。
    osDelay(1);
  }
  /* USER CODE END StartTransportTask */
}

/* USER CODE BEGIN Header_StartRouterTask */
/**
* @brief Function implementing the routerTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartRouterTask */
void StartRouterTask(void *argument)
{
  /* USER CODE BEGIN StartRouterTask */
  (void)argument;

  for(;;)
  {
    //从接收队列处理一条消息，校验后移交对应业务队列。
    mps_router_process(&mps_context.router);
    osDelay(1);
  }
  /* USER CODE END StartRouterTask */
}

/* USER CODE BEGIN Header_StartControlTask */
/**
* @brief Function implementing the controlTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartControlTask */
void StartControlTask(void *argument)
{
  /* USER CODE BEGIN StartControlTask */
  (void)argument;

  for(;;)
  {
    //处理一条LED命令，并通过Router发布实际状态。
    mps_control_process(&mps_context.router);
    osDelay(1);
  }
  /* USER CODE END StartControlTask */
}

/* USER CODE BEGIN Header_StartSensorTask */
/**
* @brief Function implementing the sensorTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartSensorTask */
void StartSensorTask(void *argument)
{
  /* USER CODE BEGIN StartSensorTask */
  uint32_t start_tick; //本轮采集开始时间，单位毫秒
  int32_t temperature; //本轮有效芯片温度，单位0.001℃

  (void)argument;

  for(;;)
  {
    start_tick = HAL_GetTick();

    if (mps_sensor_start(&mps_context.sensor))
    {
      //等待DMA完成或错误，超时也视为本轮采集失败。
      while (!mps_context.sensor.dma_done && !mps_context.sensor.adc_error)
      {
        if ((uint32_t)(HAL_GetTick() - start_tick) >= 100)
        {
          mps_context.sensor.adc_error = true;
          break;
        }

        osDelay(1);
      }
    }

    //成功、超时或启动失败都收尾ADC DMA，再允许下一轮复用raw数组。
    if (HAL_ADC_Stop_DMA(mps_context.sensor.adc) != HAL_OK)
    {
      mps_context.sensor.adc_error = true;
    }

    if (mps_sensor_get_temperature(&mps_context.sensor, &temperature))
    {
      uint8_t payload[4]; //温度Payload，按小端序编码
      uint32_t value = (uint32_t)temperature; //转换为无符号值，便于移位取字节

      payload[0] = (uint8_t)value;
      payload[1] = (uint8_t)(value >> 8);
      payload[2] = (uint8_t)(value >> 16);
      payload[3] = (uint8_t)(value >> 24);

      if (!mps_router_publish(&mps_context.router, 0x0003, payload, sizeof(payload)))
      {
        //本轮发布失败；后续补充丢弃或背压统计。
      }
    }

    //当前RTOS为1000Hz，等待约1秒后再启动下一轮采集。
    osDelay(1000);
  }
  /* USER CODE END StartSensorTask */
}

/* USER CODE BEGIN Header_StartLogTask */
/**
* @brief Function implementing the logTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartLogTask */
void StartLogTask(void *argument)
{
  /* USER CODE BEGIN StartLogTask */
  mps_message_pool_stats_t stats; //本轮消息池统计快照
  char message[128]; //格式化后的日志文本
  int length; //实际日志长度，不包含结尾的\0
  uint16_t queue_count[5]; //RX、Control、High、Medium、Low队列的当前数量快照
  uint16_t queue_peak[5];  //对应五条队列的历史峰值快照
  uint32_t low_dropped;    //Low队列拒绝入队次数快照

  (void)argument;

  for(;;)
  {
    mps_message_pool_get_stats(&mps_context.pool, &stats);

    length = snprintf(message, sizeof(message),
                      "pool used=%u/%u peak=%u alloc_fail=%lu retain_fail=%lu release_fail=%lu",
                      (unsigned)stats.used_count,
                      (unsigned)MPS_MESSAGE_POOL_CAPACITY,
                      (unsigned)stats.peak_used_count,
                      (unsigned long)stats.allocation_failure_count,
                      (unsigned long)stats.retain_failure_count,
                      (unsigned long)stats.release_failure_count);

    if (length > 0 && (size_t)length < sizeof(message))
    {
      if (!mps_router_publish(&mps_context.router, 0x0004, (const uint8_t *)message, (uint16_t)length))
      {
        //本轮日志未入队，不阻塞，下一轮再发布。
      }
    }

    //上一条日志已复制到消息池，复用message保存各任务最低剩余栈字节数。
    length = snprintf(message, sizeof(message),
                      "stack free T=%lu R=%lu C=%lu S=%lu L=%lu",
                      (unsigned long)osThreadGetStackSpace(transportTaskHandle),
                      (unsigned long)osThreadGetStackSpace(routerTaskHandle),
                      (unsigned long)osThreadGetStackSpace(controlTaskHandle),
                      (unsigned long)osThreadGetStackSpace(sensorTaskHandle),
                      (unsigned long)osThreadGetStackSpace(logTaskHandle));

    if (length > 0 && (size_t)length < sizeof(message))
    {
      if (!mps_router_publish(&mps_context.router, 0x0004, (const uint8_t *)message, (uint16_t)length))
      {
        //本轮栈统计日志未入队，下一轮再发布。
      }
    }

    //只在临界区内复制管理字段，格式化和发布都放在退出之后。
    taskENTER_CRITICAL();
    queue_count[0] = mps_context.router.rx_queue.count;
    queue_peak[0] = mps_context.router.rx_queue.peak_count;
    queue_count[1] = mps_context.router.control_queue.count;
    queue_peak[1] = mps_context.router.control_queue.peak_count;
    queue_count[2] = mps_context.router.tx_queue.high.count;
    queue_peak[2] = mps_context.router.tx_queue.high.peak_count;
    queue_count[3] = mps_context.router.tx_queue.medium.count;
    queue_peak[3] = mps_context.router.tx_queue.medium.peak_count;
    queue_count[4] = mps_context.router.tx_queue.low.count;
    queue_peak[4] = mps_context.router.tx_queue.low.peak_count;
    low_dropped = mps_context.router.tx_queue.low_dropped_count;
    taskEXIT_CRITICAL();

    length = snprintf(message, sizeof(message),
                      "queue now/peak RX=%u/%u C=%u/%u H=%u/%u M=%u/%u L=%u/%u drop=%lu",
                      (unsigned)queue_count[0], (unsigned)queue_peak[0],
                      (unsigned)queue_count[1], (unsigned)queue_peak[1],
                      (unsigned)queue_count[2], (unsigned)queue_peak[2],
                      (unsigned)queue_count[3], (unsigned)queue_peak[3],
                      (unsigned)queue_count[4], (unsigned)queue_peak[4],
                      (unsigned long)low_dropped);

    if (length > 0 && (size_t)length < sizeof(message))
    {
      if (!mps_router_publish(&mps_context.router, 0x0004, (const uint8_t *)message, (uint16_t)length))
      {
        //本轮队列统计日志未入队，下一轮再发布。
      }
    }

    osDelay(1000);
  }
  /* USER CODE END StartLogTask */
}

/* Private application code --------------------------------------------------*/
/* USER CODE BEGIN Application */

/* USER CODE END Application */

