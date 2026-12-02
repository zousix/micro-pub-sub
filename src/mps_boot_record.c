#include "mps_boot_record.h"
#include "mps_crc32.h"

#include <string.h>

//从给定字节位置读取小端16位整数。
static uint16_t read_u16_le(const uint8_t *bytes)
{
    return (uint16_t)((uint16_t)bytes[0]
                   | ((uint16_t)bytes[1] << 8));
}

//从给定字节位置读取小端32位整数。
static uint32_t read_u32_le(const uint8_t *bytes)
{
    return (uint32_t)bytes[0]
         | ((uint32_t)bytes[1] << 8)
         | ((uint32_t)bytes[2] << 16)
         | ((uint32_t)bytes[3] << 24);
}

bool mps_boot_record_encode(const mps_boot_record_t *record, uint8_t *out_bytes, size_t capacity)
{
    if (record == NULL || out_bytes == NULL || capacity < MPS_BOOT_RECORD_SIZE)
    {
        return false;
    }

    //记录头：magic、格式版本和固定长度均按小端序编码。
    out_bytes[0] = (uint8_t)MPS_BOOT_RECORD_MAGIC;
    out_bytes[1] = (uint8_t)(MPS_BOOT_RECORD_MAGIC >> 8);
    out_bytes[2] = (uint8_t)(MPS_BOOT_RECORD_MAGIC >> 16);
    out_bytes[3] = (uint8_t)(MPS_BOOT_RECORD_MAGIC >> 24);

    out_bytes[4] = (uint8_t)MPS_BOOT_RECORD_VERSION;
    out_bytes[5] = (uint8_t)(MPS_BOOT_RECORD_VERSION >> 8);

    out_bytes[6] = (uint8_t)MPS_BOOT_RECORD_SIZE;
    out_bytes[7] = (uint8_t)(MPS_BOOT_RECORD_SIZE >> 8);

    //序号由上层决定，编码时不自动递增。
    out_bytes[8] = (uint8_t)record->sequence;
    out_bytes[9] = (uint8_t)(record->sequence >> 8);
    out_bytes[10] = (uint8_t)(record->sequence >> 16);
    out_bytes[11] = (uint8_t)(record->sequence >> 24);

    //App A镜像信息：只保存字段数值，不读取App所在的Flash。
    out_bytes[12] = (uint8_t)record->app_a.app_address;
    out_bytes[13] = (uint8_t)(record->app_a.app_address >> 8);
    out_bytes[14] = (uint8_t)(record->app_a.app_address >> 16);
    out_bytes[15] = (uint8_t)(record->app_a.app_address >> 24);

    out_bytes[16] = (uint8_t)record->app_a.image_size;
    out_bytes[17] = (uint8_t)(record->app_a.image_size >> 8);
    out_bytes[18] = (uint8_t)(record->app_a.image_size >> 16);
    out_bytes[19] = (uint8_t)(record->app_a.image_size >> 24);

    out_bytes[20] = (uint8_t)record->app_a.image_crc32;
    out_bytes[21] = (uint8_t)(record->app_a.image_crc32 >> 8);
    out_bytes[22] = (uint8_t)(record->app_a.image_crc32 >> 16);
    out_bytes[23] = (uint8_t)(record->app_a.image_crc32 >> 24);

    out_bytes[24] = (uint8_t)record->app_a.image_version;
    out_bytes[25] = (uint8_t)(record->app_a.image_version >> 8);
    out_bytes[26] = (uint8_t)(record->app_a.image_version >> 16);
    out_bytes[27] = (uint8_t)(record->app_a.image_version >> 24);

    //App B镜像信息：字段顺序和小端编码方式与App A一致。
    out_bytes[28] = (uint8_t)record->app_b.app_address;
    out_bytes[29] = (uint8_t)(record->app_b.app_address >> 8);
    out_bytes[30] = (uint8_t)(record->app_b.app_address >> 16);
    out_bytes[31] = (uint8_t)(record->app_b.app_address >> 24);

    out_bytes[32] = (uint8_t)record->app_b.image_size;
    out_bytes[33] = (uint8_t)(record->app_b.image_size >> 8);
    out_bytes[34] = (uint8_t)(record->app_b.image_size >> 16);
    out_bytes[35] = (uint8_t)(record->app_b.image_size >> 24);

    out_bytes[36] = (uint8_t)record->app_b.image_crc32;
    out_bytes[37] = (uint8_t)(record->app_b.image_crc32 >> 8);
    out_bytes[38] = (uint8_t)(record->app_b.image_crc32 >> 16);
    out_bytes[39] = (uint8_t)(record->app_b.image_crc32 >> 24);

    out_bytes[40] = (uint8_t)record->app_b.image_version;
    out_bytes[41] = (uint8_t)(record->app_b.image_version >> 8);
    out_bytes[42] = (uint8_t)(record->app_b.image_version >> 16);
    out_bytes[43] = (uint8_t)(record->app_b.image_version >> 24);

    //启动状态明确编码为单字节，保留字节统一清零。
    out_bytes[44] = (uint8_t)record->confirmed_slot;
    out_bytes[45] = (uint8_t)record->pending_slot;
    out_bytes[46] = record->trial_started ? 1 : 0;

    for (size_t i = 47; i < 56; i++)
    {
        out_bytes[i] = 0;
    }

    uint32_t record_crc = mps_crc32(out_bytes, 56); //根据本次编码的前56字节重新计算CRC32。

    out_bytes[56] = (uint8_t)record_crc;
    out_bytes[57] = (uint8_t)(record_crc >> 8);
    out_bytes[58] = (uint8_t)(record_crc >> 16);
    out_bytes[59] = (uint8_t)(record_crc >> 24);

    //编码结果始终为未提交状态，实际Flash提交由后续写入流程完成。
    out_bytes[60] = (uint8_t)MPS_BOOT_RECORD_UNCOMMITTED;
    out_bytes[61] = (uint8_t)(MPS_BOOT_RECORD_UNCOMMITTED >> 8);
    out_bytes[62] = (uint8_t)(MPS_BOOT_RECORD_UNCOMMITTED >> 16);
    out_bytes[63] = (uint8_t)(MPS_BOOT_RECORD_UNCOMMITTED >> 24);

    return true;
}

bool mps_boot_record_decode(const uint8_t *bytes, size_t length, mps_boot_record_t *out_record)
{
    if (bytes == NULL || out_record == NULL || length != MPS_BOOT_RECORD_SIZE)
    {
        return false;
    }

    uint32_t marker = read_u32_le(&bytes[60]); //读取记录末尾的提交标记。

    if (marker != MPS_BOOT_RECORD_COMMITTED)
    {
        return false;
    }

    uint32_t magic = read_u32_le(&bytes[0]); //读取记录标识。

    if (magic != MPS_BOOT_RECORD_MAGIC)
    {
        return false;
    }

    uint16_t version = read_u16_le(&bytes[4]); //记录格式版本。
    uint16_t record_length = read_u16_le(&bytes[6]); //记录内部声明的字节数。

    if (version != MPS_BOOT_RECORD_VERSION || record_length != MPS_BOOT_RECORD_SIZE)
    {
        return false;
    }

    uint32_t stored_crc = read_u32_le(&bytes[56]); //记录中保存的CRC32。
    uint32_t actual_crc = mps_crc32(bytes, 56); //对记录内容重新计算的CRC32。

    if (actual_crc != stored_crc)
    {
        return false;
    }

    //当前格式要求偏移47～55的保留字节全部为0。
    for (size_t i = 47; i < 56; i++)
    {
        if (bytes[i] != 0)
        {
            return false;
        }
    }

    //已确认槽只能为A或B；待试运行槽允许为空，试运行标记只能为0或1。
    if (bytes[44] != MPS_APP_SLOT_A && bytes[44] != MPS_APP_SLOT_B)
    {
        return false;
    }

    if (bytes[45] > MPS_APP_SLOT_B || bytes[46] > 1)
    {
        return false;
    }

    //待试运行槽不能与已确认槽相同；没有待试运行槽时不能标记为已试运行。
    if (bytes[45] == bytes[44])
    {
        return false;
    }

    if (bytes[45] == MPS_APP_SLOT_NONE && bytes[46] != 0)
    {
        return false;
    }

    mps_boot_record_t decoded = {0}; //临时解码结果，所有检查通过前不修改调用者的输出。

    decoded.sequence = read_u32_le(&bytes[8]);

    decoded.app_a.app_address = read_u32_le(&bytes[12]);
    decoded.app_a.image_size = read_u32_le(&bytes[16]);
    decoded.app_a.image_crc32 = read_u32_le(&bytes[20]);
    decoded.app_a.image_version = read_u32_le(&bytes[24]);

    decoded.app_b.app_address = read_u32_le(&bytes[28]);
    decoded.app_b.image_size = read_u32_le(&bytes[32]);
    decoded.app_b.image_crc32 = read_u32_le(&bytes[36]);
    decoded.app_b.image_version = read_u32_le(&bytes[40]);

    decoded.confirmed_slot = (mps_app_slot_t)bytes[44];
    decoded.pending_slot = (mps_app_slot_t)bytes[45];
    decoded.trial_started = bytes[46] != 0;

    decoded.record_crc32 = stored_crc;
    decoded.commit_marker = marker;

    //两份镜像信息必须对应各自固定的槽，即使为空槽也保留其起始地址。
    if (decoded.app_a.app_address != 0x08020000 || decoded.app_b.app_address != 0x08040000)
    {
        return false;
    }

    //空槽允许记录为长度0；非空槽必须通过镜像信息范围检查。
    if (decoded.app_a.image_size != 0 && !mps_image_info_valid(&decoded.app_a))
    {
        return false;
    }

    if (decoded.app_b.image_size != 0 && !mps_image_info_valid(&decoded.app_b))
    {
        return false;
    }

    //已确认槽和待试运行槽都不能选择没有有效镜像的空槽。
    if ((decoded.confirmed_slot == MPS_APP_SLOT_A || decoded.pending_slot == MPS_APP_SLOT_A) && decoded.app_a.image_size == 0)
    {
        return false;
    }

    if ((decoded.confirmed_slot == MPS_APP_SLOT_B || decoded.pending_slot == MPS_APP_SLOT_B) && decoded.app_b.image_size == 0)
    {
        return false;
    }

    *out_record = decoded;
    return true;
}

//仅检查一份固定64字节记录是否全为擦除值；由已检查参数的选择函数调用。
static bool record_empty(const uint8_t *bytes)
{
    for (size_t i = 0; i < MPS_BOOT_RECORD_SIZE; i++)
    {
        if (bytes[i] != 0xFF)
        {
            return false;
        }
    }

    return true;
}

mps_boot_record_status_t mps_boot_record_select(const uint8_t *first_bytes, const uint8_t *second_bytes, mps_boot_record_t *out_record, uint8_t *out_index)
{
    if (first_bytes == NULL || second_bytes == NULL || out_record == NULL || out_index == NULL)
    {
        return MPS_BOOT_RECORD_BAD_ARGUMENT;
    }

    mps_boot_record_t first_record; //区1解码结果，仅在first_valid为true时使用。
    mps_boot_record_t second_record; //区2解码结果，仅在second_valid为true时使用。

    bool first_valid = mps_boot_record_decode(first_bytes, MPS_BOOT_RECORD_SIZE, &first_record);
    bool second_valid = mps_boot_record_decode(second_bytes, MPS_BOOT_RECORD_SIZE, &second_record);

    if (!first_valid && !second_valid)
    {
        if (record_empty(first_bytes) && record_empty(second_bytes))
        {
            return MPS_BOOT_RECORD_EMPTY;
        }

        return MPS_BOOT_RECORD_INVALID;
    }

    if (first_valid && !second_valid)
    {
        *out_record = first_record;
        *out_index = 0;
        return MPS_BOOT_RECORD_OK;
    }

    if (!first_valid && second_valid)
    {
        *out_record = second_record;
        *out_index = 1;
        return MPS_BOOT_RECORD_OK;
    }

    //两份有效记录序号相同时，只接受字节内容也完全相同的情况。
    if (first_record.sequence == second_record.sequence)
    {
        if (memcmp(first_bytes, second_bytes, MPS_BOOT_RECORD_SIZE) != 0)
        {
            return MPS_BOOT_RECORD_CONFLICT;
        }

        *out_record = first_record;
        *out_index = 0;
        return MPS_BOOT_RECORD_OK;
    }

    uint32_t difference = second_record.sequence - first_record.sequence; //无符号减法按32位回绕。

    if (difference == UINT32_C(0x80000000))
    {
        return MPS_BOOT_RECORD_CONFLICT;
    }

    if (difference < UINT32_C(0x80000000))
    {
        *out_record = second_record;
        *out_index = 1;
    }
    else
    {
        *out_record = first_record;
        *out_index = 0;
    }

    return MPS_BOOT_RECORD_OK;
}
