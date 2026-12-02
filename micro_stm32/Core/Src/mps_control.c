#include "mps_control.h"
#include "mps_frame.h"
#include "main.h"

#include <stddef.h>

static uint8_t led_state; //LED实际状态：0表示关闭，1表示打开。

//每次处理一条LED命令，释放接收引用后发布实际状态。
void mps_control_process(mps_router_t *router)
{
  mps_message_handle_t handle;
  mps_frame_view_t frame_view;
  mps_frame_decode_result_t decode_result;

  if (router == NULL || router->pool == NULL) return;

  if (!mps_router_take_control(router,&handle)) return;

  decode_result = mps_frame_decode(router->pool,handle,&frame_view);
  if (decode_result != MPS_FRAME_DECODE_OK)
  {
    mps_message_pool_release(router->pool,handle);
    return;
  }

  led_state = frame_view.payload[0];
  HAL_GPIO_WritePin(GPIOA,GPIO_PIN_6,led_state ? GPIO_PIN_RESET : GPIO_PIN_SET);

  mps_message_pool_release(router->pool,handle);

  if (!mps_router_publish(router,0x0002,&led_state,1)) return;
}
