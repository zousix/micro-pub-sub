#include "mps_boot_storage.h"
#include "mps_boot_record.h"
#include "stm32f4xx_hal.h"

bool mps_boot_record_erase(uint8_t index)
{
    if (index > 1)
    {
        return false;
    }

    if (__HAL_FLASH_GET_FLAG(FLASH_FLAG_BSY) != RESET)
    {
        return false;
    }

    uint32_t sector = index == 0 ? FLASH_SECTOR_2 : FLASH_SECTOR_3; //记录区0/1对应硬件Sector 2/3。

    FLASH_EraseInitTypeDef erase = {0}; //本次扇区擦除参数。
    erase.TypeErase = FLASH_TYPEERASE_SECTORS; //按扇区擦除，不执行整片擦除。
    erase.Sector = sector; //只允许前面选出的Sector 2或3。
    erase.NbSectors = 1; //只擦除一个扇区。
    erase.VoltageRange = FLASH_VOLTAGE_RANGE_3; //板卡供电约3.3V，使用2.7～3.6V范围。

    if (HAL_FLASH_Unlock() != HAL_OK)
    {
        return false;
    }

    //清除上一轮留下的完成和错误标志，避免旧状态影响本轮擦除。
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_EOP | FLASH_FLAG_OPERR | FLASH_FLAG_WRPERR |
                          FLASH_FLAG_PGAERR | FLASH_FLAG_PGPERR | FLASH_FLAG_PGSERR);

    uint32_t sector_error = UINT32_MAX; //HAL输出的失败扇区编号，全部成功时为FFFFFFFF。
    HAL_StatusTypeDef result = HAL_FLASHEx_Erase(&erase, &sector_error);
    HAL_StatusTypeDef lock_result = HAL_FLASH_Lock(); //擦除失败时也尝试重新锁定。

    return result == HAL_OK && sector_error == UINT32_MAX && lock_result == HAL_OK;
}

bool mps_boot_record_write(uint8_t index, const uint8_t *bytes, size_t length)
{
    if (index > 1 || bytes == NULL || length != MPS_BOOT_RECORD_SIZE)
    {
        return false;
    }

    uint8_t snapshot[MPS_BOOT_RECORD_SIZE]; //擦除前保存输入，避免输入本身位于目标Flash时被擦掉。

    for (size_t i = 0; i < MPS_BOOT_RECORD_SIZE; i++)
    {
        snapshot[i] = bytes[i];
    }

    //只接受未提交的编码结果；本地副本模拟已提交，复用解码检查格式、CRC和字段组合。
    for (size_t i = 60; i < MPS_BOOT_RECORD_SIZE; i++)
    {
        if (snapshot[i] != UINT8_MAX)
        {
            return false;
        }
    }

    for (size_t i = 60; i < MPS_BOOT_RECORD_SIZE; i++)
    {
        snapshot[i] = 0;
    }

    mps_boot_record_t checked_record; //仅用于擦除前验证输入记录，不读取App固件。

    if (!mps_boot_record_decode(snapshot, sizeof(snapshot), &checked_record))
    {
        return false;
    }

    if (!mps_boot_record_erase(index))
    {
        return false;
    }

    if (HAL_FLASH_Unlock() != HAL_OK)
    {
        return false;
    }

    uint32_t address = index == 0 ? 0x08008000 : 0x0800C000; //目标记录区起点，与Sector 2/3对应。
    HAL_StatusTypeDef result = HAL_OK; //前60字节的编程结果。

    for (size_t offset = 0; offset < 60; offset += 4)
    {
        uint32_t value = (uint32_t)snapshot[offset]
                       | ((uint32_t)snapshot[offset + 1] << 8)
                       | ((uint32_t)snapshot[offset + 2] << 16)
                       | ((uint32_t)snapshot[offset + 3] << 24);

        result = HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, address + (uint32_t)offset, value);

        if (result != HAL_OK)
        {
            break;
        }
    }

    FLASH_FlushCaches(); //App可能启用了Flash缓存，读回前清除旧数据。
    const volatile uint8_t *flash_bytes = (const volatile uint8_t *)address; //指向实际Flash，逐字节读回。
    bool matches = result == HAL_OK; //编程失败时不继续比较或提交。

    if (matches)
    {
        for (size_t i = 0; i < 60; i++)
        {
            if (flash_bytes[i] != snapshot[i])
            {
                matches = false;
                break;
            }
        }
    }

    HAL_StatusTypeDef commit_result = HAL_ERROR; //只有内容正确时才进行最终提交。

    if (matches)
    {
        commit_result = HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, address + 60, MPS_BOOT_RECORD_COMMITTED);
    }

    FLASH_FlushCaches(); //提交字可能与前60字节共用缓存行，确认前再次刷新。
    HAL_StatusTypeDef lock_result = HAL_FLASH_Lock(); //编程或读回失败时仍重新锁定。

    if (commit_result != HAL_OK || lock_result != HAL_OK)
    {
        return false;
    }

    uint32_t marker = *(const volatile uint32_t *)(address + 60); //确认最后4字节确实完成提交。

    return marker == MPS_BOOT_RECORD_COMMITTED;
}

mps_boot_record_status_t mps_boot_record_load(mps_boot_record_t *out_record, uint8_t *out_index)
{
    const uint8_t *first_bytes = (const uint8_t *)0x08008000; //记录区1起点。
    const uint8_t *second_bytes = (const uint8_t *)0x0800C000; //记录区2起点。

    return mps_boot_record_select(first_bytes, second_bytes, out_record, out_index);
}
