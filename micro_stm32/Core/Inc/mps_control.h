#ifndef MPS_CONTROL_H
#define MPS_CONTROL_H

#include "mps_router.h"

//从Control队列处理一条LED命令，通过Router发布state/led；队列为空时立即返回。
void mps_control_process(mps_router_t *router);

#endif
