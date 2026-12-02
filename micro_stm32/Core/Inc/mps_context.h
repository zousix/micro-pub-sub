#ifndef MPS_CONTEXT_H
#define MPS_CONTEXT_H

#include "mps_transport.h"
#include "mps_router.h"
#include "mps_sensor.h"
#include "mps_ota.h"

typedef struct
{
  mps_transport_t transport; //SPI链路上下文，由Transport任务操作
  mps_message_pool_t pool;   //Transport、Router和Control共用的静态消息池
  mps_router_t router;       //路由、业务队列、发送队列和Retain表
  mps_sensor_t sensor;       //Sensor任务使用的ADC句柄、静态采样数组和ISR事件
  mps_ota_context_t ota;     //由Transport任务保留的同一份OTA会话及待发状态
} mps_context_t;             //STM32端唯一的运行上下文

//对象只在mps_context.c中定义；初始化和任务入口访问同一份内存。
//共享对象本身不提供并发保护，任务接入前需保护消息池和队列。
extern mps_context_t mps_context;

#endif
