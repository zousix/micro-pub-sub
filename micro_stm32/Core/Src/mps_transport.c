#include "mps_transport.h"
#include "mps_frame.h"
#include "mps_sequence.h"

#include <string.h>

//接受新session_id时清除旧会话中的序号、待确认帧和重试状态。
static void reset_link_session(mps_transport_t *transport, uint32_t session_id)
{
  if ((transport->pending_tx_seq != 0) && (transport->uncertain_tx_seq == 0))
  {
    transport->uncertain_tx_seq = transport->pending_tx_seq;
  }

  transport->session_id = session_id;
  transport->session_echo_pending = true;
  transport->last_tx_seq = 0;
  transport->pending_tx_seq = 0;
  transport->reboot_after_ack = false; //换会话清零序号不能当成Success收到ACK。
  transport->last_rx_seq = 0;
  transport->tx_needs_send = false;
  transport->ack_wait_start_tick = 0;
  transport->retry_due_tick = 0;
  transport->retry_count = 0;
  transport->retry_backoff = false;
  transport->retransmit = false;
  transport->retry_exhausted = false;
  transport->payload_tx_length = 0;
  transport->received_frame_ready = false;
  transport->received_frame_tx_seq = 0;
}

bool mps_transport_take_uncertain_tx(mps_transport_t *transport, uint32_t *out_tx_seq)
{
  if (transport == NULL || out_tx_seq == NULL || transport->uncertain_tx_seq == 0) return false;

  *out_tx_seq = transport->uncertain_tx_seq;
  transport->uncertain_tx_seq = 0;
  return true;
}

bool mps_transport_commit_received_frame(mps_transport_t *transport)
{
  if (transport == NULL || transport->received_frame_ready == false) return false;

  if (transport->received_frame_tx_seq != 0)
  {
    transport->last_rx_seq = transport->received_frame_tx_seq;
  }

  transport->received_frame_ready = false;
  transport->received_frame_tx_seq = 0;
  return true;
}

//建立一个STM32 Transport实例：只绑定硬件并清空运行状态，不启动DMA。
void mps_transport_init(mps_transport_t *transport, SPI_HandleTypeDef *spi, GPIO_TypeDef *ready_port, uint16_t ready_pin, GPIO_TypeDef *claim_port, uint16_t claim_pin)
{
  //清除上次运行留下的缓冲区、事件和统计。
  memset(transport, 0, sizeof(*transport));

  //保存本Transport独占的SPI和READY/CLAIM硬件资源。
  transport->spi = spi;
  transport->ready_port = ready_port;
  transport->ready_pin = ready_pin;
  transport->claim_port = claim_port;
  transport->claim_pin = claim_pin;

  //session_id已由memset清为0；空闲状态下可以开始首次链路头交换。
  transport->state = MPS_TRANSPORT_IDLE;
}

//DMA完成中断只留下事件；不在中断中解码或切换主状态。
void mps_transport_on_spi_complete(mps_transport_t *transport)
{
  transport->dma_done = true;
}

//SPI错误中断只留下事件；恢复动作由主循环中的状态机执行。
void mps_transport_on_spi_error(mps_transport_t *transport)
{
  transport->spi_error = true;
}

//把已编码业务帧复制到STM32 Transport，等待后续事务发送。
bool mps_transport_set_tx_frame(mps_transport_t *transport, const uint8_t *frame, uint16_t frame_length, bool reliable)
{
  if (transport == NULL || frame == NULL) return false;
  if (frame_length < 11 || frame_length > MPS_LINK_MAX_WIRE_SIZE) return false;
  if (transport->session_id == 0 || transport->state != MPS_TRANSPORT_IDLE) return false;
  if (transport->payload_tx_length != 0 || transport->pending_tx_seq != 0) return false;

  memcpy(transport->payload_tx, frame, frame_length);

  if (reliable)
  {
    transport->last_tx_seq = mps_seq_next(transport->last_tx_seq);
    transport->pending_tx_seq = transport->last_tx_seq;
  }
  else
  {
    transport->pending_tx_seq = 0;
  }

  transport->tx_needs_send = true;
  transport->payload_tx_length = frame_length;
  return true;
}

//空闲阶段：准备本端链路头并启动24字节DMA。
static void start_header(mps_transport_t *transport, GPIO_PinState claim_state)
{
  mps_link_header_t tx_header = {0};
  bool encode_ok;
  HAL_StatusTypeDef dma_status;

  //上一帧尚未成功进入Router时保持背压，避免下一次DMA覆盖payload_rx。
  if (transport->received_frame_ready) return;

  //会话已建立时，只有Linux声明CLAIM才启动新事务。
  if ((transport->session_id != 0) &&
      (transport->session_echo_pending == false) &&
      (claim_state != GPIO_PIN_SET))
  {
    return;
  }

  //握手阶段发送SESSION_RESET；普通链路头始终携带最近接收确认。
  if ((transport->session_id == 0) ||
      (transport->session_echo_pending == true))
  {
    tx_header.flags = MPS_LINK_FLAG_SESSION_RESET;
  }
  else
  {
    tx_header.ack_seq = transport->last_rx_seq;

    if (transport->tx_needs_send &&
        transport->payload_tx_length > 0)
    {
      tx_header.flags = MPS_LINK_FLAG_HAS_DATA;
      if (transport->retransmit)
      {
        tx_header.flags |= MPS_LINK_FLAG_RETRANSMIT;
      }
      tx_header.valid_length = transport->payload_tx_length;
      tx_header.wire_length = transport->payload_tx_length;
      tx_header.tx_seq = transport->pending_tx_seq;
    }
  }
  tx_header.session_id = transport->session_id;

  //将链路头字段转换为SPI线路上的24字节。
  encode_ok = mps_link_header_encode(&tx_header, transport->tx_bytes);
  if (encode_ok == false)
  {
    transport->error_count++;
    transport->state = MPS_TRANSPORT_RECOVERY;
    return;
  }

  //新事务开始前清理接收缓冲区和旧事件。
  memset(transport->rx_bytes, 0, sizeof(transport->rx_bytes));
  transport->dma_done = false;
  transport->spi_error = false;

  //装载全双工DMA：发出tx_bytes，同时把Linux数据收到rx_bytes。
  dma_status = HAL_SPI_TransmitReceive_DMA(transport->spi, transport->tx_bytes, transport->rx_bytes, MPS_LINK_HEADER_SIZE);
  if (dma_status != HAL_OK)
  {
    transport->error_count++;
    transport->state = MPS_TRANSPORT_RECOVERY;
    return;
  }

  //DMA成功待命后才通知Linux可以开始SPI交换。
  transport->phase_start_tick = HAL_GetTick();
  transport->phase_claim_seen = (claim_state == GPIO_PIN_SET);
  HAL_GPIO_WritePin(transport->ready_port, transport->ready_pin, GPIO_PIN_SET);
  transport->state = MPS_TRANSPORT_WAIT_HEADER;
}

//链路头阶段：等待DMA完成，然后解码和检查Linux链路头。
static void finish_header(mps_transport_t *transport, GPIO_PinState claim_state)
{
  mps_link_decode_result_t decode_result;

  if (transport->spi_error == true)
  {
    HAL_GPIO_WritePin(transport->ready_port, transport->ready_pin, GPIO_PIN_RESET);
    transport->spi_error = false;
    if (transport->pending_tx_seq != 0) transport->retransmit = true;
    transport->error_count++;
    transport->state = MPS_TRANSPORT_RECOVERY;
    return;
  }

  //DMA完成回调尚未发生，本轮不处理接收缓冲区。
  if (transport->dma_done == false)
  {
    if ((claim_state == GPIO_PIN_SET) && (transport->phase_claim_seen == false))
    {
      transport->phase_claim_seen = true;
      transport->phase_start_tick = HAL_GetTick();
    }

    if (transport->phase_claim_seen && (claim_state != GPIO_PIN_SET))
    {
      HAL_GPIO_WritePin(transport->ready_port, transport->ready_pin, GPIO_PIN_RESET);
      transport->error_count++;
      transport->state = MPS_TRANSPORT_RECOVERY;
    }
    else if (transport->phase_claim_seen &&
             ((uint32_t)(HAL_GetTick() - transport->phase_start_tick) >= MPS_SPI_PHASE_TIMEOUT_MS))
    {
      HAL_GPIO_WritePin(transport->ready_port, transport->ready_pin, GPIO_PIN_RESET);
      transport->error_count++;
      transport->state = MPS_TRANSPORT_RECOVERY;
    }
    return;
  }

  transport->dma_done = false;
  HAL_GPIO_WritePin(transport->ready_port, transport->ready_pin, GPIO_PIN_RESET);

  decode_result = mps_link_header_decode(transport->rx_bytes, &transport->rx_header);
  if (decode_result != MPS_LINK_DECODE_OK)
  {
    transport->error_count++;
    transport->state = MPS_TRANSPORT_RECOVERY;
    return;
  }

  //无会话时接收Linux分配的非零编号。
  if (transport->session_id == 0)
  {
    if ((transport->rx_header.flags != MPS_LINK_FLAG_SESSION_RESET) ||
        (transport->rx_header.session_id == 0))
    {
      transport->error_count++;
      transport->state = MPS_TRANSPORT_RECOVERY;
      return;
    }

    reset_link_session(transport, transport->rx_header.session_id);
  }
  //回显期间Linux也可能重新启动；允许新的非零重置编号接管中断的握手。
  else if (transport->session_echo_pending == true)
  {
    if ((transport->rx_header.flags != MPS_LINK_FLAG_SESSION_RESET) ||
        (transport->rx_header.session_id == 0))
    {
      transport->error_count++;
      transport->state = MPS_TRANSPORT_RECOVERY;
      return;
    }

    if (transport->rx_header.session_id != transport->session_id)
    {
      reset_link_session(transport, transport->rx_header.session_id);
    }
    else
    {
      transport->session_echo_pending = false;
    }
  }
  //会话建立后只接受当前已实现的正常链路头。
  else
  {
    if ((transport->rx_header.flags == MPS_LINK_FLAG_SESSION_RESET) &&
        (transport->rx_header.session_id != 0))
    {
      reset_link_session(transport, transport->rx_header.session_id);
    }
    else if ((transport->rx_header.session_id != transport->session_id) ||
        ((transport->rx_header.flags != 0) &&
         (transport->rx_header.flags != MPS_LINK_FLAG_HAS_DATA) &&
         (transport->rx_header.flags !=
          (MPS_LINK_FLAG_HAS_DATA | MPS_LINK_FLAG_RETRANSMIT))))
    {
      transport->error_count++;
      transport->state = MPS_TRANSPORT_RECOVERY;
      return;
    }

    if ((transport->session_echo_pending == false) &&
        (transport->tx_needs_send == false) &&
        mps_seq_ack_matches(transport->pending_tx_seq, transport->rx_header.ack_seq))
    {
      transport->pending_tx_seq = 0;
      transport->payload_tx_length = 0;
      transport->ack_wait_start_tick = 0;
      transport->retry_due_tick = 0;
      transport->retry_count = 0;
      transport->retry_backoff = false;
      transport->retransmit = false;
      transport->retry_exhausted = false;
    }
  }

  transport->header_count++;

  //Linux或STM32任一端有数据时，准备Payload DMA。
  if (((transport->rx_header.flags & MPS_LINK_FLAG_HAS_DATA) != 0) ||
      (transport->tx_needs_send && transport->payload_tx_length > 0))
  {
    if (claim_state != GPIO_PIN_SET)
    {
      transport->error_count++;
      transport->state = MPS_TRANSPORT_RECOVERY;
      return;
    }

    //保持READY为低，下一状态至少等待一个明确间隔后再准备Payload DMA。
    transport->payload_dma_length = transport->rx_header.wire_length;

    if (transport->tx_needs_send &&
        transport->payload_tx_length > transport->payload_dma_length)
    {
      transport->payload_dma_length = transport->payload_tx_length;
    }

    transport->payload_prepare_tick = HAL_GetTick();
    transport->state = MPS_TRANSPORT_PREPARE_PAYLOAD;
    return;
  }

  transport->state = MPS_TRANSPORT_WAIT_CLAIM_RELEASE;
}

//保持READY低电平一段时间后，准备Payload DMA。
static void prepare_payload(mps_transport_t *transport, GPIO_PinState claim_state)
{
  HAL_StatusTypeDef dma_status;

  //Linux必须在链路头和Payload两个阶段之间持续保持CLAIM。
  if (claim_state != GPIO_PIN_SET)
  {
    transport->error_count++;
    transport->state = MPS_TRANSPORT_RECOVERY;
    return;
  }

  //给Linux至少约2毫秒观察链路头阶段结束后的READY低电平。
  if ((uint32_t)(HAL_GetTick() - transport->payload_prepare_tick) < 2)
  {
    return;
  }

  if (transport->tx_needs_send &&
      transport->payload_dma_length > transport->payload_tx_length)
  {
    memset(&transport->payload_tx[transport->payload_tx_length],
           0,
           transport->payload_dma_length - transport->payload_tx_length);
  }
  memset(transport->payload_rx, 0, transport->payload_dma_length);
  transport->dma_done = false;
  transport->spi_error = false;

  //装载第二次全双工DMA：发送本端业务帧或Padding，同时接收Linux线路字节。
  dma_status = HAL_SPI_TransmitReceive_DMA(
      transport->spi,
      transport->tx_needs_send ? transport->payload_tx : transport->payload_padding,
      transport->payload_rx,
      transport->payload_dma_length);
  if (dma_status != HAL_OK)
  {
    transport->error_count++;
    transport->state = MPS_TRANSPORT_RECOVERY;
    return;
  }

  //Payload DMA准备完成后，重新拉高READY通知Linux开始交换。
  transport->phase_start_tick = HAL_GetTick();
  HAL_GPIO_WritePin(transport->ready_port, transport->ready_pin, GPIO_PIN_SET);
  transport->state = MPS_TRANSPORT_WAIT_PAYLOAD;
}

//Payload阶段：等待第二次DMA完成，成功后校验Linux业务帧。
static void finish_payload(mps_transport_t *transport, GPIO_PinState claim_state)
{
  mps_frame_decode_result_t decode_result; //业务帧解码结果
  mps_frame_view_t frame_view;             //指向payload_rx内部的零复制视图
  mps_seq_result_t seq_result;             //对端Reliable序号分类结果

  //DMA或SPI出错时，本次payload_rx不能作为完整业务帧使用。
  if (transport->spi_error == true)
  {
    HAL_GPIO_WritePin(transport->ready_port, transport->ready_pin, GPIO_PIN_RESET);
    transport->spi_error = false;
    transport->error_count++;
    transport->state = MPS_TRANSPORT_RECOVERY;
    return;
  }

  //DMA尚未收满payload_dma_length字节，本轮不继续处理。
  if (transport->dma_done == false)
  {
    if ((claim_state != GPIO_PIN_SET) ||
        ((uint32_t)(HAL_GetTick() - transport->phase_start_tick) >= MPS_SPI_PHASE_TIMEOUT_MS))
    {
      HAL_GPIO_WritePin(transport->ready_port, transport->ready_pin, GPIO_PIN_RESET);
      if (transport->pending_tx_seq != 0) transport->retransmit = true;
      transport->error_count++;
      transport->state = MPS_TRANSPORT_RECOVERY;
    }
    return;
  }

  //Payload字节已全部收到payload_rx，撤销READY后只校验对端声明的有效帧。
  transport->dma_done = false;
  HAL_GPIO_WritePin(transport->ready_port, transport->ready_pin, GPIO_PIN_RESET);

  //本端帧已完成一次线路发送；Best Effort立即释放，Reliable保留等待ACK。
  if (transport->tx_needs_send)
  {
    transport->tx_needs_send = false;
    transport->retransmit = false;
    if (transport->pending_tx_seq == 0)
    {
      transport->payload_tx_length = 0;
    }
    else
    {
      transport->ack_wait_start_tick = HAL_GetTick();
    }
  }

  //只有Linux声明有数据时，payload_rx中才包含需要解码的业务帧。
  if ((transport->rx_header.flags & MPS_LINK_FLAG_HAS_DATA) != 0)
  {
    decode_result = mps_frame_decode_bytes(transport->payload_rx, transport->rx_header.valid_length, &frame_view);
    if (decode_result != MPS_FRAME_DECODE_OK)
    {
      transport->error_count++;
      transport->state = MPS_TRANSPORT_RECOVERY;
      return;
    }

    //tx_seq=0表示Best Effort；非零序号按停止等待规则分类。
    if (transport->rx_header.tx_seq != 0)
    {
      seq_result = mps_seq_classify(transport->last_rx_seq, transport->rx_header.tx_seq);
      if (seq_result == MPS_SEQ_BAD)
      {
        transport->error_count++;
        transport->state = MPS_TRANSPORT_RECOVERY;
        return;
      }

      if (seq_result == MPS_SEQ_NEW)
      {
        transport->received_frame = frame_view;
        transport->received_frame_tx_seq = transport->rx_header.tx_seq;
        transport->received_frame_ready = true;
      }
    }
    else
    {
      transport->received_frame = frame_view;
      transport->received_frame_tx_seq = 0;
      transport->received_frame_ready = true;
    }
  }

  //当前阶段只验证业务帧；Router交付留到后续功能。
  transport->state = MPS_TRANSPORT_WAIT_CLAIM_RELEASE;
}

//事务收尾：等待Linux撤销CLAIM后回到空闲状态。
static void wait_claim_release(mps_transport_t *transport, GPIO_PinState claim_state)
{
  if (claim_state == GPIO_PIN_SET)
  {
    return;
  }

  transport->state = MPS_TRANSPORT_IDLE;
}

//恢复阶段：停止未完成的DMA，丢弃本次事务并等待CLAIM释放。
static void recover(mps_transport_t *transport, GPIO_PinState claim_state)
{
  HAL_SPI_StateTypeDef spi_state;

  HAL_GPIO_WritePin(transport->ready_port, transport->ready_pin, GPIO_PIN_RESET);

  //活动DMA超时后，完整重建SPI2及其DMA流，避免Abort残留DMA错误状态。
  if (transport->recovery_hardware_ready == false)
  {
    spi_state = HAL_SPI_GetState(transport->spi);
    if (spi_state != HAL_SPI_STATE_READY)
    {
      (void)HAL_SPI_Abort(transport->spi);
    }

    if (HAL_SPI_DeInit(transport->spi) != HAL_OK) return;

    if (transport->spi->Instance == SPI2)
    {
      __HAL_RCC_SPI2_FORCE_RESET();
      __HAL_RCC_SPI2_RELEASE_RESET();
      HAL_NVIC_ClearPendingIRQ(SPI2_IRQn);
      HAL_NVIC_ClearPendingIRQ(DMA1_Stream3_IRQn);
      HAL_NVIC_ClearPendingIRQ(DMA1_Stream4_IRQn);
    }

    if (HAL_SPI_Init(transport->spi) != HAL_OK) return;

    transport->recovery_hardware_ready = true;
  }

  transport->dma_done = false;
  transport->spi_error = false;
  memset(transport->rx_bytes, 0, sizeof(transport->rx_bytes));

  if (claim_state == GPIO_PIN_SET)
  {
    return;
  }

  transport->recovery_hardware_ready = false;
  transport->state = MPS_TRANSPORT_IDLE;
}

//主循环反复调用；每次只处理当前一个等待阶段。
void mps_transport_process(mps_transport_t *transport)
{
  GPIO_PinState claim_state;

  claim_state = HAL_GPIO_ReadPin(transport->claim_port, transport->claim_pin);

  switch (transport->state)
  {
    case MPS_TRANSPORT_IDLE:
      //退避结束后，允许下一次事务重传原Reliable帧。
      if (transport->retry_backoff &&
          (int32_t)(HAL_GetTick() - transport->retry_due_tick) >= 0)
      {
        transport->retry_backoff = false;
        transport->retransmit = true;
        transport->tx_needs_send = true;
      }

      //第3次重传后仍未收到ACK，停止继续重试并进入恢复。
      if ((transport->pending_tx_seq != 0) &&
          (transport->tx_needs_send == false) &&
          (transport->retry_backoff == false) &&
          (transport->retry_exhausted == false) &&
          ((uint32_t)(HAL_GetTick() - transport->ack_wait_start_tick) >= MPS_ACK_TIMEOUT_MS) &&
          (transport->retry_count >= MPS_MAX_RETRIES))
      {
        transport->retry_exhausted = true;
        transport->error_count++;
        transport->state = MPS_TRANSPORT_RECOVERY;
        break;
      }

      //ACK超时后按20/40/80毫秒退避，尚未到期时继续处理其他链路事务。
      if ((transport->pending_tx_seq != 0) &&
          (transport->tx_needs_send == false) &&
          (transport->retry_backoff == false) &&
          (transport->retry_exhausted == false) &&
          ((uint32_t)(HAL_GetTick() - transport->ack_wait_start_tick) >= MPS_ACK_TIMEOUT_MS) &&
          (transport->retry_count < MPS_MAX_RETRIES))
      {
        transport->retry_due_tick =
            HAL_GetTick() + (MPS_RETRY_BACKOFF_BASE_MS << transport->retry_count);
        transport->retry_count++;
        transport->retry_backoff = true;
      }

      start_header(transport, claim_state);
      break;

    case MPS_TRANSPORT_WAIT_HEADER:
      finish_header(transport, claim_state);
      break;

    case MPS_TRANSPORT_PREPARE_PAYLOAD:
      prepare_payload(transport, claim_state);
      break;

    case MPS_TRANSPORT_WAIT_PAYLOAD:
      finish_payload(transport, claim_state);
      break;

    case MPS_TRANSPORT_WAIT_CLAIM_RELEASE:
      wait_claim_release(transport, claim_state);
      break;

    case MPS_TRANSPORT_RECOVERY:
      recover(transport, claim_state);
      break;

    default:
      transport->error_count++;
      transport->state = MPS_TRANSPORT_RECOVERY;
      break;
  }
}
