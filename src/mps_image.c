#include "mps_image.h"

#include <stddef.h>

bool mps_image_info_valid(const mps_image_info_t *info)
{
  if (info == NULL)
  {
    return false;
  }

  bool is_app_a = info->app_address == 0x08020000; //是否为App A槽起点
  bool is_app_b = info->app_address == 0x08040000; //是否为App B槽起点

  if (!is_app_a && !is_app_b)
  {
    return false;
  }

  if (info->image_size < 8 || info->image_size > 0x20000)
  {
    return false;
  }

  return true;
}
