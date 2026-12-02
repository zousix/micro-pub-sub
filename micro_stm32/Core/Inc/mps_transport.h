#ifndef MPS_TRANSPORT_H
#define MPS_TRANSPORT_H

#include "mps_frame.h"
#include "mps_link_header.h"
#include "stm32f4xx_hal.h"

#include <stdbool.h>
#include <stdint.h>

#define MPS_ACK_TIMEOUT_MS 200
#define MPS_SPI_PHASE_TIMEOUT_MS 100
#define MPS_MAX_RETRIES 3
#define MPS_RETRY_BACKOFF_BASE_MS 20

typedef enum
{
  MPS_TRANSPORT_IDLE,               //DMA未运行，可以准备新事务
  MPS_TRANSPORT_WAIT_HEADER,        //等待24字节链路头DMA完成
  MPS_TRANSPORT_PREPARE_PAYLOAD,    //保持READY低电平后准备业务帧DMA
  MPS_TRANSPORT_WAIT_PAYLOAD,       //等待业务帧DMA完成
  MPS_TRANSPORT_WAIT_CLAIM_RELEASE, //事务完成，等待Linux释放CLAIM
  MPS_TRANSPORT_RECOVERY            //当前事务失败，等待恢复链路
} mps_transport_state_t;            //只保留需要跨主循环等待的状态

typedef struct
{
  SPI_HandleTypeDef *spi;      //Transport独占的SPI Slave句柄
  GPIO_TypeDef *ready_port;    //READY输出端口
  uint16_t ready_pin;          //READY输出引脚
  GPIO_TypeDef *claim_port;    //CLAIM输入端口
  uint16_t claim_pin;          //CLAIM输入引脚

  mps_transport_state_t state; //当前等待阶段
  uint32_t session_id;         //0表示尚未建立链路会话
  bool session_echo_pending;   //已收到Linux分配的编号，等待向Linux回显

  uint32_t last_tx_seq;    //本会话最后分配过的Reliable发送序号
  uint32_t pending_tx_seq; //当前待确认的Reliable发送序号，0表示没有
  uint32_t last_rx_seq;    //最后成功提交的对端Reliable序号，同时作为ack_seq返回
  bool tx_needs_send;      //当前payload_tx是否应在下一次事务中发送
  uint32_t ack_wait_start_tick; //本端Reliable帧发送完成、开始等待ACK的时刻
  uint32_t retry_due_tick;      //退避结束、允许重传的时刻
  uint8_t retry_count;          //已经重传的次数，范围0～3
  bool retry_backoff;           //当前是否处于重传退避
  bool retransmit;              //下一次发送是否为重传
  bool retry_exhausted;         //3次重传后仍未确认
  bool reboot_after_ack;       //当前待确认帧为本次OTA的Success，确认且事务结束后复位
  uint32_t uncertain_tx_seq;    //会话重置时结果不确定的旧Reliable序号，0表示没有

  uint8_t tx_bytes[MPS_LINK_HEADER_SIZE]; //STM32发给Linux的链路头字节
  uint8_t rx_bytes[MPS_LINK_HEADER_SIZE]; //STM32从Linux收到的链路头字节
  mps_link_header_t rx_header;            //rx_bytes成功解码后的Linux链路头

  uint8_t payload_tx[MPS_LINK_MAX_WIRE_SIZE];      //待发送业务帧，Reliable确认前保持不变
  uint8_t payload_rx[MPS_LINK_MAX_WIRE_SIZE];      //STM32从Linux收到的业务帧和Padding
  uint8_t payload_padding[MPS_LINK_MAX_WIRE_SIZE]; //本端无数据时供DMA发送的全零Padding
  uint16_t payload_tx_length;              //payload_tx中STM32待发送业务帧的有效长度
  mps_frame_view_t received_frame;         //指向payload_rx中新业务帧的零复制解码结果
  bool received_frame_ready;               //存在一帧尚未交给主循环的新业务帧
  uint32_t received_frame_tx_seq;          //待提交接收帧的Reliable序号，Best Effort为0
  uint16_t payload_dma_length;             //Payload阶段本次DMA交换字节数
  uint32_t payload_prepare_tick;            //链路头结束并拉低READY时的毫秒计时
  uint32_t phase_start_tick;                //当前SPI DMA阶段开始等待完成的时刻
  bool phase_claim_seen;                    //当前链路头DMA阶段是否已经观察到CLAIM有效

  volatile bool dma_done;  //当前SPI DMA阶段完成事件
  volatile bool spi_error; //SPI或DMA错误事件
  bool recovery_hardware_ready; //本次RECOVERY是否已完成SPI和DMA重新初始化

  uint32_t header_count; //通过校验的链路头数量
  uint32_t error_count;  //链路头、SPI或DMA错误总数
} mps_transport_t;       //STM32一条SPI链路的运行上下文

//绑定SPI和握手GPIO并建立无会话初始状态；所有指针必须有效。
void mps_transport_init(mps_transport_t *transport, SPI_HandleTypeDef *spi, GPIO_TypeDef *ready_port, uint16_t ready_pin, GPIO_TypeDef *claim_port, uint16_t claim_pin);

//由Transport Task或当前裸机主循环反复调用，推进状态机。
void mps_transport_process(mps_transport_t *transport);

//由归属该Transport的HAL SPI DMA完成回调调用。
void mps_transport_on_spi_complete(mps_transport_t *transport);

//由归属该Transport的HAL SPI错误回调调用。
void mps_transport_on_spi_error(mps_transport_t *transport);

//把已编码业务帧装入STM32发送缓冲区；Reliable帧分配非零序号并等待ACK。
//成功返回true，忙或参数无效返回false。
bool mps_transport_set_tx_frame(mps_transport_t *transport, const uint8_t *frame, uint16_t frame_length, bool reliable);

//Router成功接收当前帧后调用；此时才推进Reliable ACK并清除待交付状态。
bool mps_transport_commit_received_frame(mps_transport_t *transport);

//取出并清除会话重置产生的结果不确定发送序号；没有待报告结果时返回false。
bool mps_transport_take_uncertain_tx(mps_transport_t *transport, uint32_t *out_tx_seq);

#endif
