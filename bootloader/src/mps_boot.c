#include "mps_boot.h"
#include "mps_crc32.h"
#include "stm32f407xx.h"

typedef void (*mps_boot_entry_t)(void); //无参数、无返回值的应用启动函数指针类型。

bool mps_boot_vectors_valid(uint32_t app_address, uint32_t app_size)
{
    bool is_app_a = app_address == 0x08020000 && app_size == 0x20000; //是否为完整的App A槽。
    bool is_app_b = app_address == 0x08040000 && app_size == 0x20000; //是否为完整的App B槽。

    if (!is_app_a && !is_app_b)
    {
        return false;
    }

    uint32_t stack_top = *(volatile const uint32_t *)app_address; //读取App向量表中的初始栈顶值。

    if (stack_top <= 0x20000000 || stack_top > 0x20020000)
    {
        return false;
    }

    if ((stack_top & 0x7) != 0)
    {
        return false;
    }

    uint32_t reset_handler = *(volatile const uint32_t *)(app_address + 4); //读取App向量表中的启动入口值。

    if ((reset_handler & 0x1) == 0)
    {
        return false;
    }

    uint32_t reset_address = reset_handler & ~1U; //去掉Thumb标志，取得实际指令地址。

    if (reset_address < app_address || reset_address >= app_address + app_size)
    {
        return false;
    }

    return true;
}

bool mps_boot_image_valid(const mps_image_info_t *info)
{
    if (!mps_image_info_valid(info))
    {
        return false;
    }

    const uint8_t *image = (const uint8_t *)info->app_address; //指向已验证范围的App固件，不复制数据。
    uint32_t actual_crc = mps_crc32(image, info->image_size); //只校验原始bin的有效字节。

    if (actual_crc != info->image_crc32)
    {
        return false;
    }

    if (!mps_boot_vectors_valid(info->app_address, 0x20000))
    {
        return false;
    }

    uint32_t reset_handler = *(volatile const uint32_t *)(info->app_address + 4); //读取启动入口值。
    uint32_t reset_address = reset_handler & ~1U; //去掉Thumb标志，取得实际指令地址。

    //前面的向量检查已验证下界，这里限制入口必须位于实际固件长度内。
    if (reset_address >= info->app_address + info->image_size)
    {
        return false;
    }

    return true;
}

_Noreturn void mps_boot_jump(uint32_t app_address)
{
    uint32_t reset_handler = *(volatile const uint32_t *)(app_address + 4); //读取App的启动入口值。
    mps_boot_entry_t app_entry = (mps_boot_entry_t)reset_handler; //将入口值转换成函数指针，保留Thumb标志。

    __disable_irq(); //交接期间暂时禁止CPU响应普通中断。

    SysTick->CTRL = 0; //停止SysTick计数并关闭其中断请求。
    SysTick->LOAD = 0; //清除重装载值。
    SysTick->VAL = 0; //清除当前计数值。
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk; //清除已挂起的SysTick异常。

    //STM32F407的82个外设中断覆盖3组32位寄存器。
    for (uint32_t i = 0; i < 3; i++)
    {
        NVIC->ICER[i] = 0xFFFFFFFF; //禁用本组外设中断。
        NVIC->ICPR[i] = 0xFFFFFFFF; //清除本组外设中断的挂起状态。
    }

    SCB->VTOR = app_address; //改用App槽起点处的向量表。
    __DSB(); //确保前面的内存和寄存器访问完成。
    __ISB(); //使后续指令按更新后的系统状态执行。

    //当前App的Reset_Handler第一条指令会设置SP为_estack；保持Bootloader栈直到进入该入口。
    //此方案要求沿用已核对的App启动文件，不能用于入口依赖调用者预先换栈的任意镜像。
    app_entry(); //通过函数指针进入App的Reset_Handler，由启动代码设置App栈顶。

    //App启动流程不应返回；意外返回时停在这里，不返回Bootloader调用者。
    while (1)
    {
    }
}
