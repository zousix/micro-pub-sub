#ifndef MPS_LINUX_TRANSPORT_H
#define MPS_LINUX_TRANSPORT_H

#include "mps_link_header.h"
#include "mps_linux_gpio.h"
#include "mps_linux_spi.h"

#include <stdbool.h>
#include <stdint.h>

#define MPS_LINUX_ACK_TIMEOUT_MS 200
#define MPS_LINUX_MAX_RETRIES 3
#define MPS_LINUX_RETRY_BACKOFF_BASE_MS 20
#define MPS_LINUX_CLAIM_RELEASE_MS 3 //STM32每1ms轮询一次，为事务收尾留出观察CLAIM低电平的时间

typedef struct
{
  mps_linux_spi_t *spi;                         //已经打开的SPI设备
  mps_linux_gpio_t *gpio;                       //已经打开的READY和CLAIM
  uint32_t timeout_ms;                         //GPIO握手等待超时
  uint32_t session_id;                         //已确认的会话编号，0表示尚未建立
  uint32_t last_tx_seq;                        //Linux最后分配的Reliable发送序号
  uint32_t pending_tx_seq;                     //等待STM32确认的发送序号，0表示没有
  uint32_t last_rx_seq;                        //最后成功提交给上层的STM32 Reliable序号
  bool received_frame_ready;                  //payload_rx中存在尚未成功移交的新帧
  uint32_t received_frame_tx_seq;             //待提交接收帧的Reliable序号，Best Effort为0
  bool tx_needs_send;                          //当前payload_tx是否需要在下一次事务发送
  uint64_t ack_wait_start_ms;                  //开始等待ACK的单调时钟毫秒值
  uint64_t retry_due_ms;                       //退避结束、允许重传的单调时钟毫秒值
  uint8_t retry_count;                         //已经重传的次数，范围0～3
  bool retry_backoff;                          //当前是否处于重传退避
  bool retransmit;                             //下一次发送是否为重传
  bool retry_exhausted;                        //3次重传后仍未确认
  uint32_t uncertain_tx_seq;                   //会话重置时结果不确定的旧Reliable序号
  uint8_t header_tx[MPS_LINK_HEADER_SIZE];       //编码后的发送链路头
  uint8_t header_rx[MPS_LINK_HEADER_SIZE];       //收到的链路头字节
  uint8_t payload_tx[MPS_LINK_MAX_WIRE_SIZE];      //Linux待发送帧，Reliable确认前保留
  uint8_t payload_rx[MPS_LINK_MAX_WIRE_SIZE];      //Linux接收STM32线路数据
  uint8_t payload_padding[MPS_LINK_MAX_WIRE_SIZE]; //Linux本端无数据时使用的全零Padding
  uint16_t payload_tx_length;                      //payload_tx中的有效帧长度
} mps_linux_transport_t;                       //由单一调用者使用的Linux链路上下文

//绑定已打开的SPI和GPIO，清空会话；成功返回0，失败返回-1并设置errno。
//spi和gpio必须在Transport使用期间保持有效，由调用者负责关闭。
int mps_linux_transport_init(mps_linux_transport_t *transport, mps_linux_spi_t *spi, mps_linux_gpio_t *gpio, uint32_t timeout_ms);

//生成新的非零会话编号，完成SESSION_RESET交换并验证STM32回显。
//成功返回0并保存session_id，失败返回-1且不标记会话已建立。
int mps_linux_transport_handshake(mps_linux_transport_t *transport);

//已建立会话后，执行一次双向链路头和可选业务帧交换。
//tx_frame为已编码的完整业务帧；tx_length为0时允许tx_frame为NULL。
//reliable为true时分配非零序号并保留原帧，执行ACK超时和最多3次重传。
//rx_length必须非NULL；成功时写入STM32业务帧长度，无反向帧时写0。
//成功表示物理事务完成，不表示STM32已经执行业务动作。
//收到新帧后须成功移交上层并调用commit_received_frame，才能再次交换。
int mps_linux_transport_exchange(mps_linux_transport_t *transport, const uint8_t *tx_frame, uint16_t tx_length, bool reliable, uint16_t *rx_length);

//上层成功接收当前帧后调用；推进Reliable ACK并清除待提交状态。
//无待提交帧或参数无效时返回false；由独占Transport的SPI线程调用。
bool mps_linux_transport_commit_received_frame(mps_linux_transport_t *transport);

//取出并清除会话重置产生的结果不确定发送序号；没有待报告结果时返回false。
bool mps_linux_transport_take_uncertain_tx(mps_linux_transport_t *transport, uint32_t *out_tx_seq);

#endif
