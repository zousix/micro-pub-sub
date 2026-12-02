#ifndef MPS_LINUX_CONTEXT_H
#define MPS_LINUX_CONTEXT_H

#include "mps_linux_message_pool.h"
#include "mps_linux_qos_queue.h"
#include "mps_linux_queue.h"
#include "mps_linux_spi.h"
#include "mps_linux_gpio.h"
#include "mps_linux_transport.h"

#include <stdatomic.h>

typedef struct
{
  mps_linux_message_pool_t message_pool; //Application和Router共享的静态消息池
  mps_linux_queue_t publish_queue;       //Application向Router移交发布消息句柄
  mps_linux_queue_t router_rx_queue;     //SPI向Router移交收到的STM32消息句柄
  mps_linux_queue_t application_queue;   //Router向Application移交合法的STM32消息句柄
  mps_linux_qos_queue_t spi_tx_queue;    //Router按优先级向SPI Thread移交待发消息句柄

  mps_linux_spi_t spi;                  //由SPI Thread独占的SPI设备上下文
  mps_linux_gpio_t gpio;                //由SPI Thread独占的READY和CLAIM设备上下文
  mps_linux_transport_t transport;      //绑定SPI和GPIO的会话、可靠传输状态及收发缓冲区
  atomic_bool stopping;                //true表示主线程要求工作线程退出
  atomic_bool worker_failed;           //true表示工作线程在未请求停止时提前退出
  const char *ota_file_path;           //启动参数中的bin路径，指向argv；NULL表示普通业务模式
  uint32_t ota_image_version;          //准备发送的新固件版本，创建线程前设置
  uint32_t ota_session_id;             //本次升级编号，非0；创建线程前设置
  uint32_t ota_image_size;             //Application在发布end/cancel标记前设置，供SPI核对终态
  bool ota_start_sent;                 //仅Application维护，失败时判断是否需要取消远端会话
  atomic_bool ota_success;             //Application已取得本次合法Success
  atomic_bool ota_ack_sent;            //SPI已完成终态Success/Canceled的ACK事务
  atomic_bool ota_done;                //Application已关闭文件并完成发送或取消收尾
  atomic_bool ota_cancel_requested;    //main收到退出信号，要求接收阶段先取消
  atomic_bool ota_end_requested;       //已经进入结束校验阶段，不再中断已提交决定
  atomic_bool ota_cancel_sent;         //正在等待本次Canceled及其ACK
} mps_linux_context_t;                  //Linux程序的共享运行上下文

//在线程启动前初始化消息池和四条队列；仅用于尚未初始化的共享资源。
//成功返回0；失败回滚已初始化资源，返回-1并保留errno，不打开链路。
int mps_linux_context_init_resources(mps_linux_context_t *context);

//在线程启动前首次打开板级SPI和GPIO并绑定Transport；已打开设备须先关闭。
//使用spidev2.0、100kHz、mode0、READY=GPIO8、CLAIM=GPIO9；OTA握手超时5秒，普通模式100ms。
//成功返回0，失败返回-1并保留errno；消息池和队列须另外初始化。
int mps_linux_context_open_link(mps_linux_context_t *context);

#endif
