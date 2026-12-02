#define _POSIX_C_SOURCE 200809L

#include "mps_linux_ota.h"
#include "mps_frame.h"
#include "mps_crc32.h"

#include <errno.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

//Application唯一消费者；状态等待共用解码、释放、退出及5秒超时处理。
static bool wait_status(mps_linux_context_t *context, const mps_ota_start_t *start, uint8_t expected_state, uint32_t expected_received)
{
    if (context == NULL || start == NULL || start->session_id == 0 || start->image_size == 0 ||
        start->image_size > 0x20000 || expected_received > start->image_size)
    {
        errno = EINVAL;
        return false;
    }
    struct timespec begin;
    if (clock_gettime(CLOCK_MONOTONIC, &begin) < 0) return false;
    while (!atomic_load(&context->stopping))
    {
        if (atomic_load(&context->worker_failed))
        {
            errno = ECONNABORTED;
            return false;
        }
        if (expected_state != 4 && expected_state != 6 && atomic_load(&context->ota_cancel_requested))
        {
            errno = ECANCELED;
            return false;
        }
        struct timespec now;
        if (clock_gettime(CLOCK_MONOTONIC, &now) < 0) return false;
        int64_t elapsed = ((int64_t)now.tv_sec - begin.tv_sec) * 1000000000LL + now.tv_nsec - begin.tv_nsec;
        if (elapsed >= 5000000000LL)
        {
            errno = ETIMEDOUT;
            return false;
        }
        mps_message_handle_t handle;
        if (mps_linux_queue_try_pop(&context->application_queue, &handle) < 0)
        {
            if (errno != EAGAIN) return false;
            struct timespec pause = {0, 1000000};
            if (nanosleep(&pause, NULL) < 0 && errno != EINTR) return false;
            continue;
        }
        mps_frame_view_t view;
        bool matched = false;
        bool failed = false;
        bool canceled = false;
        uint16_t error = 0;
        if (mps_frame_decode(&context->message_pool.pool, handle, &view) == MPS_FRAME_DECODE_OK &&
            view.topic_id == 0x000A && view.payload_length == 12)
        {
            const uint8_t *b = view.payload;
            uint32_t id = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
            uint32_t size = (uint32_t)b[8] | ((uint32_t)b[9] << 8) | ((uint32_t)b[10] << 16) | ((uint32_t)b[11] << 24);
            error = (uint16_t)((uint16_t)b[6] | ((uint16_t)b[7] << 8));
            if (id == start->session_id && b[5] <= 100 && size <= start->image_size)
            {
                matched = b[4] == expected_state && error == 0 &&
                          (expected_state == 6 || size == expected_received);
                if (expected_state == 1) matched = matched && b[5] == 0;
                if (expected_state == 4) matched = matched && b[5] == 100;
                failed = b[4] == 5 && error != 0;
                canceled = b[4] == 6 && error == 0;
            }
        }
        (void)mps_linux_message_pool_release(&context->message_pool, handle);
        if (matched) return true;
        if (failed)
        {
            fprintf(stderr, "OTA失败，错误码：%u\n", (unsigned int)error);
            errno = EIO;
            return false;
        }
        if (canceled)
        {
            errno = ECANCELED;
            return false;
        }
    }
    errno = ECANCELED;
    return false;
}

bool mps_linux_ota_file_info(FILE *firmware, uint32_t *out_size, uint32_t *out_crc32)
{
    if (firmware == NULL || out_size == NULL || out_crc32 == NULL)
    {
        errno = EINVAL;
        return false;
    }

    if (fseek(firmware, 0, SEEK_END) != 0) return false;

    long file_size = ftell(firmware);
    if (file_size < 0) return false;
    if (file_size < 8 || file_size > 0x20000)
    {
        errno = EINVAL;
        return false;
    }
    if (fseek(firmware, 0, SEEK_SET) != 0) return false;

    uint32_t image_size = (uint32_t)file_size;
    uint8_t *image = malloc(image_size); //只使用Linux RAM，暂存整份bin以调用现有CRC32函数。
    if (image == NULL)
    {
        errno = ENOMEM;
        return false;
    }

    size_t count = fread(image, 1, image_size, firmware);
    if (count != image_size)
    {
        free(image);
        errno = EIO;
        return false;
    }

    uint32_t image_crc32 = mps_crc32(image, image_size);
    free(image);

    //后续发送从头读取；所有步骤成功后才交付输出。
    if (fseek(firmware, 0, SEEK_SET) != 0) return false;
    *out_size = image_size;
    *out_crc32 = image_crc32;
    return true;
}

bool mps_linux_ota_begin_file(mps_linux_context_t *context, FILE *firmware, uint32_t session_id, uint32_t image_version, mps_ota_start_t *out_start, uint32_t *out_expected_received)
{
    if (context == NULL || firmware == NULL || session_id == 0 || out_start == NULL || out_expected_received == NULL)
    {
        errno = EINVAL;
        return false;
    }
    if (atomic_load(&context->stopping) || atomic_load(&context->worker_failed))
    {
        errno = ECANCELED;
        return false;
    }

    mps_ota_start_t start = {0}; //在同一流程中保留准备发送的文件信息。
    if (!mps_linux_ota_file_info(firmware, &start.image_size, &start.image_crc32))
    {
        return false;
    }
    start.session_id = session_id;
    start.image_version = image_version;
    context->ota_image_size = start.image_size;

    if (!mps_linux_ota_publish_start(context, &start))
    {
        return false;
    }
    context->ota_start_sent = true;
    if (!mps_linux_ota_wait_ready(context, &start))
    {
        return false;
    }

    uint32_t offset = 0; //发送第一块，不在仅入队成功时推进发送偏移。
    uint16_t chunk_length;
    if (!mps_linux_ota_publish_file_chunk(context, firmware, &start, offset, &chunk_length))
    {
        return false;
    }

    uint32_t expected_received = offset + chunk_length; //下一步应等待STM32确认的累计字节数。
    *out_start = start;
    *out_expected_received = expected_received;
    return true;
}

bool mps_linux_ota_send_file(mps_linux_context_t *context, FILE *firmware, uint32_t session_id, uint32_t image_version)
{
    if (context == NULL)
    {
        errno = EINVAL;
        return false;
    }
    mps_ota_start_t start;
    uint32_t expected_received;
    bool remote_failed = false;
    context->ota_start_sent = false;
    if (atomic_load(&context->ota_cancel_requested))
    {
        errno = ECANCELED;
        return false;
    }
    if (!mps_linux_ota_begin_file(context, firmware, session_id, image_version, &start, &expected_received))
    {
        remote_failed = context->ota_start_sent && errno == EIO;
        goto failed;
    }
    if (!mps_linux_ota_wait_progress(context, &start, expected_received))
    {
        remote_failed = errno == EIO;
        goto failed;
    }
    uint32_t offset = expected_received;
    while (offset < start.image_size)
    {
        if (atomic_load(&context->ota_cancel_requested))
        {
            errno = ECANCELED;
            goto failed;
        }
        uint16_t length;
        if (!mps_linux_ota_publish_file_chunk(context, firmware, &start, offset, &length)) goto failed;
        expected_received = offset + length;
        if (!mps_linux_ota_wait_progress(context, &start, expected_received))
        {
            remote_failed = errno == EIO;
            goto failed;
        }
        offset = expected_received;
    }
    if (atomic_load(&context->ota_cancel_requested))
    {
        errno = ECANCELED;
        goto failed;
    }
    //发布前置标记，SPI只能在本次end发起后把Success当作退出终态。
    atomic_store(&context->ota_end_requested, true);
    if (!mps_linux_ota_publish_end(context, start.session_id))
    {
        atomic_store(&context->ota_end_requested, false);
        goto failed;
    }
    return mps_linux_ota_wait_success(context, &start);

failed:
    {
        int saved = errno;
        //明确Failed已结束本次请求；未知中断或用户取消才发送清理命令，保留原始错误。
        if (context->ota_start_sent && !remote_failed && !atomic_load(&context->stopping) &&
            !atomic_load(&context->worker_failed) && !atomic_load(&context->ota_end_requested))
        {
            mps_ota_start_t cancel = {.session_id = session_id, .image_size = context->ota_image_size};
            atomic_store(&context->ota_cancel_sent, true);
            if (!mps_linux_ota_publish_cancel(context, session_id) || !wait_status(context, &cancel, 6, 0))
            {
                atomic_store(&context->ota_cancel_sent, false);
                fprintf(stderr, "OTA取消未确认，远端状态需在重新连接时确认\n");
            }
        }
        errno = saved;
        return false;
    }
}

bool mps_linux_ota_wait_ready(mps_linux_context_t *context, const mps_ota_start_t *start)
{
    return wait_status(context, start, 1, 0);
}

bool mps_linux_ota_wait_progress(mps_linux_context_t *context, const mps_ota_start_t *start, uint32_t expected_received)
{
    if (expected_received == 0)
    {
        errno = EINVAL;
        return false;
    }
    return wait_status(context, start, 2, expected_received);
}

bool mps_linux_ota_wait_success(mps_linux_context_t *context, const mps_ota_start_t *start)
{
    return wait_status(context, start, 4, start != NULL ? start->image_size : 0);
}

bool mps_linux_ota_publish_start(mps_linux_context_t *context, const mps_ota_start_t *start)
{
    if (context == NULL || start == NULL || start->session_id == 0 ||
        start->image_size == 0 || start->image_size > 0x20000)
    {
        errno = EINVAL;
        return false;
    }
    if (atomic_load(&context->stopping) || atomic_load(&context->worker_failed))
    {
        errno = ECANCELED;
        return false;
    }

    uint8_t payload[16]; //显式编码4个32位字段，不能直接发送结构体内存。
    payload[0] = (uint8_t)start->session_id;
    payload[1] = (uint8_t)(start->session_id >> 8);
    payload[2] = (uint8_t)(start->session_id >> 16);
    payload[3] = (uint8_t)(start->session_id >> 24);
    payload[4] = (uint8_t)start->image_size;
    payload[5] = (uint8_t)(start->image_size >> 8);
    payload[6] = (uint8_t)(start->image_size >> 16);
    payload[7] = (uint8_t)(start->image_size >> 24);
    payload[8] = (uint8_t)start->image_crc32;
    payload[9] = (uint8_t)(start->image_crc32 >> 8);
    payload[10] = (uint8_t)(start->image_crc32 >> 16);
    payload[11] = (uint8_t)(start->image_crc32 >> 24);
    payload[12] = (uint8_t)start->image_version;
    payload[13] = (uint8_t)(start->image_version >> 8);
    payload[14] = (uint8_t)(start->image_version >> 16);
    payload[15] = (uint8_t)(start->image_version >> 24);

    mps_message_handle_t handle; //入队前由本函数持有，成功后归publish_queue。
    int saved_errno; //清理时保留原始失败原因。
    if (mps_linux_message_pool_allocate(&context->message_pool, &handle) < 0)
    {
        return false;
    }
    if (!mps_frame_encode(&context->message_pool.pool, handle, 0x0007, payload, sizeof(payload)))
    {
        errno = EINVAL;
        goto release;
    }

    while (mps_linux_queue_try_push(&context->publish_queue, handle) < 0)
    {
        if (errno != EAGAIN)
        {
            goto release;
        }
        if (atomic_load(&context->stopping) || atomic_load(&context->worker_failed))
        {
            errno = ECANCELED;
            goto release;
        }

        struct timespec interval = {0, 1000000}; //暂满时约1ms后重试，不持有队列锁。
        while (nanosleep(&interval, &interval) < 0)
        {
            if (errno != EINTR)
            {
                goto release;
            }
        }
    }
    return true;

release:
    saved_errno = errno;
    (void)mps_linux_message_pool_release(&context->message_pool, handle);
    errno = saved_errno;
    return false;
}

bool mps_linux_ota_publish_cancel(mps_linux_context_t *context, uint32_t session_id)
{
    if (context == NULL || session_id == 0)
    {
        errno = EINVAL;
        return false;
    }
    if (atomic_load(&context->stopping) || atomic_load(&context->worker_failed))
    {
        errno = ECANCELED;
        return false;
    }

    uint8_t payload[4]; //与start使用同一升级编号，按小端序编码。
    payload[0] = (uint8_t)session_id;
    payload[1] = (uint8_t)(session_id >> 8);
    payload[2] = (uint8_t)(session_id >> 16);
    payload[3] = (uint8_t)(session_id >> 24);

    mps_message_handle_t handle; //入队前由本函数持有，成功后移交给publish_queue。
    int saved_errno;
    if (mps_linux_message_pool_allocate(&context->message_pool, &handle) < 0) return false;

    if (!mps_frame_encode(&context->message_pool.pool, handle, 0x000B, payload, sizeof(payload)))
    {
        errno = EINVAL;
        goto release;
    }

    while (mps_linux_queue_try_push(&context->publish_queue, handle) < 0)
    {
        if (errno != EAGAIN) goto release;
        if (atomic_load(&context->stopping) || atomic_load(&context->worker_failed))
        {
            errno = ECANCELED;
            goto release;
        }

        struct timespec interval = {0, 1000000}; //队满时约1ms后重试，不持有队列锁。
        while (nanosleep(&interval, &interval) < 0)
        {
            if (errno != EINTR) goto release;
        }
    }
    return true;

release:
    saved_errno = errno;
    (void)mps_linux_message_pool_release(&context->message_pool, handle);
    errno = saved_errno;
    return false;
}

bool mps_linux_ota_publish_end(mps_linux_context_t *context, uint32_t session_id)
{
    if (context == NULL || session_id == 0)
    {
        errno = EINVAL;
        return false;
    }
    if (atomic_load(&context->stopping) || atomic_load(&context->worker_failed))
    {
        errno = ECANCELED;
        return false;
    }

    uint8_t payload[4];
    payload[0] = (uint8_t)session_id;
    payload[1] = (uint8_t)(session_id >> 8);
    payload[2] = (uint8_t)(session_id >> 16);
    payload[3] = (uint8_t)(session_id >> 24);

    mps_message_handle_t handle;
    int saved_errno;
    if (mps_linux_message_pool_allocate(&context->message_pool, &handle) < 0) return false;
    if (!mps_frame_encode(&context->message_pool.pool, handle, 0x0009, payload, sizeof(payload)))
    {
        errno = EINVAL;
        goto release;
    }

    while (mps_linux_queue_try_push(&context->publish_queue, handle) < 0)
    {
        if (errno != EAGAIN) goto release;
        if (atomic_load(&context->stopping) || atomic_load(&context->worker_failed))
        {
            errno = ECANCELED;
            goto release;
        }
        struct timespec interval = {0, 1000000};
        while (nanosleep(&interval, &interval) < 0)
        {
            if (errno != EINTR) goto release;
        }
    }
    return true;

release:
    saved_errno = errno;
    (void)mps_linux_message_pool_release(&context->message_pool, handle);
    errno = saved_errno;
    return false;
}

bool mps_linux_ota_publish_data(mps_linux_context_t *context, uint32_t session_id, uint32_t offset, const uint8_t *data, uint16_t data_length)
{
    if (context == NULL || data == NULL || session_id == 0 || data_length == 0 || data_length > 248)
    {
        errno = EINVAL;
        return false;
    }

    if (offset >= 0x20000 || data_length > 0x20000 - offset)
    {
        errno = EINVAL;
        return false;
    }

    if (atomic_load(&context->stopping) || atomic_load(&context->worker_failed))
    {
        errno = ECANCELED;
        return false;
    }

    uint8_t payload[256]; //前8字节元数据，后面最多248字节固件正文。

    payload[0] = (uint8_t)session_id;
    payload[1] = (uint8_t)(session_id >> 8);
    payload[2] = (uint8_t)(session_id >> 16);
    payload[3] = (uint8_t)(session_id >> 24);

    payload[4] = (uint8_t)offset;
    payload[5] = (uint8_t)(offset >> 8);
    payload[6] = (uint8_t)(offset >> 16);
    payload[7] = (uint8_t)(offset >> 24);

    memcpy(&payload[8], data, data_length);

    uint16_t payload_length = 8 + data_length; //只发送本块有效Payload，不发送数组未使用的尾部。
    mps_message_handle_t handle; //入队前由本函数持有，成功入队后归队列。
    int saved_errno; //释放失败路径引用时保留原始错误原因。

    if (mps_linux_message_pool_allocate(&context->message_pool, &handle) < 0)
    {
        return false;
    }

    if (!mps_frame_encode(&context->message_pool.pool, handle, 0x0008, payload, payload_length))
    {
        errno = EINVAL;
        goto release;
    }

    //固件块不能因发布队列暂满而丢弃；不在等待时持有队列或消息池互斥锁。
    while (mps_linux_queue_try_push(&context->publish_queue, handle) < 0)
    {
        if (errno != EAGAIN)
        {
            goto release;
        }

        if (atomic_load(&context->stopping) || atomic_load(&context->worker_failed))
        {
            errno = ECANCELED;
            goto release;
        }

        struct timespec interval = {0, 1000000}; //重试之间等待约1ms。

        while (nanosleep(&interval, &interval) < 0)
        {
            if (errno != EINTR)
            {
                goto release;
            }
        }
    }

    return true;

release:
    saved_errno = errno;
    (void)mps_linux_message_pool_release(&context->message_pool, handle);
    errno = saved_errno;
    return false;
}

bool mps_linux_ota_publish_file_chunk(mps_linux_context_t *context, FILE *firmware, const mps_ota_start_t *start, uint32_t offset, uint16_t *out_length)
{
    if (context == NULL || firmware == NULL || start == NULL || out_length == NULL)
    {
        errno = EINVAL;
        return false;
    }

    if (start->session_id == 0 || start->image_size == 0 || start->image_size > 0x20000 || offset >= start->image_size)
    {
        errno = EINVAL;
        return false;
    }

    if (atomic_load(&context->stopping) || atomic_load(&context->worker_failed))
    {
        errno = ECANCELED;
        return false;
    }

    //每次按请求偏移定位，失败后重试同一块不会因文件游标已经前移而跳过数据。
    clearerr(firmware);

    if (fseek(firmware, (long)offset, SEEK_SET) != 0)
    {
        return false;
    }

    uint32_t remaining = start->image_size - offset; //本次声明的镜像中尚未发送的字节数。
    uint16_t chunk_length = remaining > 248 ? 248 : (uint16_t)remaining;
    uint8_t chunk[248]; //只保存当前一块；发布函数在返回前已复制进消息池。
    size_t count = fread(chunk, 1, chunk_length, firmware);

    if (count != chunk_length)
    {
        errno = EIO;
        return false;
    }

    if (!mps_linux_ota_publish_data(context, start->session_id, offset, chunk, (uint16_t)count))
    {
        return false;
    }

    *out_length = (uint16_t)count;
    return true;
}
