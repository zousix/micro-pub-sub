#include "mps_sequence.h"

//返回下一个非零 Reliable 消息序号。
uint32_t mps_seq_next(uint32_t current_seq)
{
  //最大值的下一序号回绕到 1，跳过 Best Effort 使用的 0。
  if (current_seq == UINT32_MAX) return 1;
  current_seq += 1;
  return current_seq;
}

//判断收到的 ACK 是否确认当前等待中的 Reliable 序号。
bool mps_seq_ack_matches(uint32_t pending_tx_seq,
                         uint32_t received_ack_seq)
{
  if (pending_tx_seq == 0) return false;

  if (pending_tx_seq == received_ack_seq) return true;
  return false;
}
//将收到的 Reliable 序号分为新消息、重复消息或非法序号。
mps_seq_result_t mps_seq_classify(uint32_t last_rx_seq,
                                  uint32_t received_tx_seq)
{
  if (received_tx_seq == 0) return MPS_SEQ_BAD;
  if (last_rx_seq == received_tx_seq) return MPS_SEQ_REPEAT;
  if (mps_seq_next(last_rx_seq) == received_tx_seq) return MPS_SEQ_NEW;
  return MPS_SEQ_BAD;
}
