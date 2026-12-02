#ifndef MPS_BOOT_RECORD_H
#define MPS_BOOT_RECORD_H

#include "mps_image.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MPS_BOOT_RECORD_SIZE 64 //Flash编码记录的固定字节数
#define MPS_BOOT_RECORD_VERSION 1 //记录格式版本，不是App固件版本
#define MPS_BOOT_RECORD_MAGIC UINT32_C(0x4253504D) //小端字节对应“MPSB”
#define MPS_BOOT_RECORD_UNCOMMITTED UINT32_C(0xFFFFFFFF) //提交位置擦除后的值
#define MPS_BOOT_RECORD_COMMITTED UINT32_C(0x00000000) //写入完成后最后编程的提交值

typedef enum
{
    MPS_BOOT_RECORD_OK = 0, //成功选中记录，不能按bool解释返回值。
    MPS_BOOT_RECORD_EMPTY, //两处64字节记录均为FF，不代表整个扇区为空。
    MPS_BOOT_RECORD_INVALID, //没有有效记录，且并非两处全部空白。
    MPS_BOOT_RECORD_CONFLICT, //同序号内容不同，或序号相差恰好半圈。
    MPS_BOOT_RECORD_BAD_ARGUMENT //输入或输出指针无效。
} mps_boot_record_status_t;

typedef enum
{
    MPS_APP_SLOT_NONE = 0, //没有指定槽
    MPS_APP_SLOT_A = 1, //App A
    MPS_APP_SLOT_B = 2 //App B
} mps_app_slot_t;

//内存中的启动记录；两个Flash记录区各保存一份完整记录的新旧副本。
//不能直接写入结构体内存；Flash编码固定64字节、小端，CRC覆盖前56字节，提交标记位于偏移60。
typedef struct
{
    uint32_t sequence; //记录更新序号

    mps_image_info_t app_a; //App A的镜像信息
    mps_image_info_t app_b; //App B的镜像信息

    mps_app_slot_t confirmed_slot; //已确认正常的槽
    mps_app_slot_t pending_slot; //等待试运行的槽
    bool trial_started; //是否已经开始过试运行

    uint32_t record_crc32; //记录内容的CRC32
    uint32_t commit_marker; //记录写入完成标记
} mps_boot_record_t;

//将记录编码到至少64字节的输出数组，不写Flash；true只表示64字节编码完成。
//重新计算记录CRC并输出未提交标记，不直接复制结构体中的CRC和提交值，也不校验启动状态组合。
bool mps_boot_record_encode(const mps_boot_record_t *record, uint8_t *out_bytes, size_t capacity);

//读取恰好64字节的已提交记录，检查格式、CRC、保留字段及镜像信息和启动状态组合。
//失败不修改out_record；成功只表示记录有效，不代表Flash中的App镜像已通过完整性校验。
bool mps_boot_record_decode(const uint8_t *bytes, size_t length, mps_boot_record_t *out_record);

//输入各指向至少64字节的记录；选择有效且更新的一份，out_index为0或1。
//仅返回OK时修改两个输出；其余状态区分空白、损坏、冲突和参数错误。
//回绕比较要求实际更新距离小于半个32位序号空间，不读写Flash或选择App。
mps_boot_record_status_t mps_boot_record_select(const uint8_t *first_bytes, const uint8_t *second_bytes, mps_boot_record_t *out_record, uint8_t *out_index);

#endif
