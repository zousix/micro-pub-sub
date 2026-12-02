#ifndef MPS_IMAGE_H
#define MPS_IMAGE_H

#include <stdbool.h>
#include <stdint.h>

//内存中的镜像信息；Flash启动记录的编码格式和提交方式后续单独定义。
typedef struct
{
  uint32_t app_address; //固件对应的App槽起始地址
  uint32_t image_size; //原始bin的有效字节数
  uint32_t image_crc32; //这些固件字节的CRC32
  uint32_t image_version; //固件版本号
} mps_image_info_t;

//仅检查信息指针、A/B槽起点和8字节～128 KiB范围内的有效长度；不读取Flash。
//通过不代表CRC、启动向量或版本策略已校验。
bool mps_image_info_valid(const mps_image_info_t *info);

#endif
