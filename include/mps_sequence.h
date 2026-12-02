#ifndef MPS_SEQUENCE_H
#define MPS_SEQUENCE_H

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
  MPS_SEQ_NEW,     //下一条应投递的新消息
  MPS_SEQ_REPEAT,  //已投递消息的重传
  MPS_SEQ_BAD      //不符合停止等待规则的序号
} mps_seq_result_t; //接收 Reliable 序号的分类结果

//返回下一个非零 Reliable 消息序号，达到最大值后回绕到 1。
uint32_t mps_seq_next(uint32_t current_seq);

//判断收到的 ACK 是否确认当前等待中的非零 Reliable 序号。
bool mps_seq_ack_matches(uint32_t pending_tx_seq,
                         uint32_t received_ack_seq);

//根据最后已投递序号，将收到的 Reliable 序号分为新消息、重复消息或非法序号。
mps_seq_result_t mps_seq_classify(uint32_t last_rx_seq,
                                  uint32_t received_tx_seq);

#endif
