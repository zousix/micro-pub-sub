#ifndef MPS_OTA_H
#define MPS_OTA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

//ota/start的内部数据结构；线路Payload固定16字节，必须逐字段按小端序编码。
//不能直接发送结构体内存；目标App槽由STM32确定，不接受任意Flash地址。
typedef struct
{
    uint32_t session_id; //本次升级编号，非0，与SPI链路会话编号不同。
    uint32_t image_size; //原始固件的有效字节数。
    uint32_t image_crc32; //整份原始固件的CRC-32/ISO-HDLC。
    uint32_t image_version; //固件版本号，按协议采用单调递增编号。
} mps_ota_start_t;

//ota/data解码视图；正文指向原Payload，不复制，原消息引用必须保持有效。
typedef struct
{
    uint32_t session_id; //所属升级编号。
    uint32_t offset; //相对于固件起点的字节偏移。
    const uint8_t *data; //指向本块固件正文，不包含前8字节元数据。
    uint16_t data_length; //本块正文长度，线路格式允许1～248字节。
} mps_ota_data_view_t;

enum
{
    MPS_OTA_ERROR_SESSION = 1, //请求没有匹配的活动会话。
    MPS_OTA_ERROR_ARGUMENT, //请求字段或数据块不合法。
    MPS_OTA_ERROR_BUSY, //已有活动升级、待试运行决定或待复位结果。
    MPS_OTA_ERROR_VERSION, //新版本不高于当前已确认版本。
    MPS_OTA_ERROR_FLASH, //备用槽擦除或写入读回检查失败。
    MPS_OTA_ERROR_CRC, //整份固件CRC32不一致。
    MPS_OTA_ERROR_VECTORS, //固件启动向量不合法。
    MPS_OTA_ERROR_RECORD, //启动记录加载、提交或读回失败。
    MPS_OTA_ERROR_TIMEOUT, //活动接收会话超时。
    MPS_OTA_ERROR_STATE //当前运行槽或接收进度不符合要求。
}; //ota/status业务错误码，与log/error编号独立。

//RAM中的升级会话进度；目标槽由STM32选定，不从线路Payload接收地址。
typedef struct
{
    bool active; //是否有未结束的升级。
    mps_ota_start_t start; //本次升级的启动信息。
    uint32_t target_address; //选定的非活动App槽起点。
    uint32_t received_size; //已按顺序接收并成功写入的固件字节数。
    uint8_t pending_status[12]; //RAM中保存尚未成功入队的ota/status Payload。
    bool status_pending; //是否有状态等待重试发布，不是Flash启动记录。
    bool reboot_pending; //结束校验成功，等待本次Success收到链路ACK后复位。
    uint16_t error_code; //本次平台操作失败原因，供Failed回复使用。
    uint32_t last_activity_tick; //STM32 HAL毫秒计时，空闲窗口检查30秒接收超时。
} mps_ota_context_t;

//系统启动时清零会话，不擦Flash；活动会话取消需走后续专门流程，不能用此函数代替。
void mps_ota_init(mps_ota_context_t *ota);

//输入为ota/start业务Payload，不是完整业务帧；长度必须恰好16字节。
//成功时还原4个字段，失败不修改out_start；不判断字段值、升级策略或操作Flash。
bool mps_ota_start_decode(const uint8_t *payload, size_t payload_length, mps_ota_start_t *out_start);

//检查非0升级编号、非空且不超过128 KiB的固件长度及严格递增的版本。
//current_version来自当前运行且已确认固件的记录；不判断会话忙状态，也不操作Flash。
bool mps_ota_start_valid(const mps_ota_start_t *start, uint32_t current_version);

//由唯一会话处理者调用；ota须已初始化，当前有活动会话时拒绝再次开始，失败不修改上下文。
//运行地址和版本由STM32取得；上层还须确认当前App已确认且没有未结束的试运行。
//成功只表示选定非活动槽并保存请求，未擦Flash、未回复Ready，也不代表允许立即接收数据。
bool mps_ota_begin(mps_ota_context_t *ota, const mps_ota_start_t *start, uint32_t running_address, uint32_t current_version);

//输入为9～256字节的ota/data Payload；成功后还原元数据并建立正文视图，失败不修改输出。
//只解码，不检查会话、偏移或Flash准备状态；使用data期间不得释放原消息引用。
bool mps_ota_data_decode(const uint8_t *payload, size_t payload_length, mps_ota_data_view_t *out_view);

//检查活动会话、编号、正文指针/长度、连续偏移及固件剩余长度，不写Flash或修改进度。
//通过只表示数据块逻辑合法，平台仍须保证目标槽已完成准备。
bool mps_ota_data_valid(const mps_ota_context_t *ota, const mps_ota_data_view_t *view);

//仅在对应正文已成功写入Flash并完成必要校验后调用；检查数据块后推进received_size。
//不执行或验证Flash写入，不可在刚收到数据时调用；失败不改变进度。
//由唯一会话处理者调用，使用view期间原消息引用须保持有效。
bool mps_ota_data_commit(mps_ota_context_t *ota, const mps_ota_data_view_t *view);

//输入为固定4字节的ota/end Payload；按小端序读出升级编号，失败不修改输出。
//只解码，不检查编号是否匹配、固件是否收齐或CRC，不保存记录或触发重启。
bool mps_ota_end_decode(const uint8_t *payload, size_t payload_length, uint32_t *out_session_id);

#endif
