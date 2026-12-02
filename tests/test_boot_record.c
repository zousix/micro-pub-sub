#include "mps_boot_record.h"
#include "mps_crc32.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #condition); return 1; } } while (0)

//独立按存储规范生成，前56字节由Python zlib得到CRC32=0x0533C15D。
static const uint8_t golden[64] = {
    0x4D, 0x50, 0x53, 0x42, 0x01, 0x00, 0x40, 0x00,
    0x78, 0x56, 0x34, 0x12, 0x00, 0x00, 0x02, 0x08,
    0x54, 0xAD, 0x00, 0x00, 0x5B, 0xD8, 0xE6, 0x9E,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x08,
    0x00, 0x10, 0x00, 0x00, 0x78, 0x56, 0x34, 0x12,
    0x02, 0x00, 0x00, 0x00, 0x01, 0x02, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x5D, 0xC1, 0x33, 0x05, 0xFF, 0xFF, 0xFF, 0xFF
};

static mps_boot_record_t fixture(void)
{
    mps_boot_record_t record = {
        .sequence = 0x12345678,
        .app_a = {0x08020000, 44372, 0x9EE6D85B, 1},
        .app_b = {0x08040000, 4096, 0x12345678, 2},
        .confirmed_slot = MPS_APP_SLOT_A,
        .pending_slot = MPS_APP_SLOT_B,
        .trial_started = false,
        .record_crc32 = 0xAABBCCDD,
        .commit_marker = MPS_BOOT_RECORD_COMMITTED
    };
    return record;
}

static void write_u32(uint8_t *bytes, uint32_t value)
{
    for (size_t i = 0; i < 4; i++)
    {
        bytes[i] = (uint8_t)(value >> (8 * i));
    }
}

static void committed_fixture(uint8_t *bytes)
{
    memcpy(bytes, golden, sizeof(golden));
    memset(&bytes[60], 0, 4); //只在RAM中模拟Flash最终提交。
}

static void refresh_crc(uint8_t *bytes)
{
    write_u32(&bytes[56], mps_crc32(bytes, 56));
}

static bool same_image(const mps_image_info_t *a, const mps_image_info_t *b)
{
    return a->app_address == b->app_address && a->image_size == b->image_size &&
           a->image_crc32 == b->image_crc32 && a->image_version == b->image_version;
}

static bool same_fields(const mps_boot_record_t *a, const mps_boot_record_t *b)
{
    return a->sequence == b->sequence && same_image(&a->app_a, &b->app_a) &&
           same_image(&a->app_b, &b->app_b) && a->confirmed_slot == b->confirmed_slot &&
           a->pending_slot == b->pending_slot && a->trial_started == b->trial_started;
}

//每个失败用例同时检查输入字节和输出结构体均未被修改。
static int rejected(const uint8_t *bytes, size_t length)
{
    mps_boot_record_t output = fixture();
    unsigned char before[sizeof(output)];
    uint8_t input_before[64];
    memcpy(before, &output, sizeof(output));
    if (bytes != NULL) memcpy(input_before, bytes, sizeof(input_before));
    CHECK(!mps_boot_record_decode(bytes, length, &output));
    CHECK(memcmp(before, &output, sizeof(output)) == 0);
    if (bytes != NULL) CHECK(memcmp(input_before, bytes, sizeof(input_before)) == 0);
    return 0;
}

static int wire_format(void)
{
    mps_boot_record_t record = fixture();
    unsigned char source_before[sizeof(record)];
    uint8_t buffer[68];
    memcpy(source_before, &record, sizeof(record));
    memset(buffer, 0xA5, sizeof(buffer));
    CHECK(mps_boot_record_encode(&record, &buffer[1], sizeof(buffer) - 1));
    CHECK(memcmp(&buffer[1], golden, sizeof(golden)) == 0);
    CHECK(memcmp(source_before, &record, sizeof(record)) == 0);
    CHECK(buffer[0] == 0xA5);
    CHECK(buffer[65] == 0xA5 && buffer[66] == 0xA5 && buffer[67] == 0xA5);

    mps_boot_record_t decoded;
    uint8_t committed[64];
    committed_fixture(committed);
    CHECK(mps_boot_record_decode(committed, sizeof(committed), &decoded));
    CHECK(same_fields(&record, &decoded));
    CHECK(decoded.record_crc32 == 0x0533C15D);
    CHECK(decoded.commit_marker == MPS_BOOT_RECORD_COMMITTED);
    return 0;
}

static int round_trip(void)
{
    for (unsigned int confirmed = 1; confirmed <= 2; confirmed++)
    {
        for (unsigned int pending = 0; pending <= 2; pending++)
        {
            if (pending == confirmed) continue;
            for (unsigned int trial = 0; trial <= 1; trial++)
            {
                if (pending == 0 && trial != 0) continue;
                mps_boot_record_t input = fixture();
                mps_boot_record_t output;
                uint8_t bytes[64];
                uint8_t snapshot[64];
                input.sequence = UINT32_MAX;
                input.confirmed_slot = (mps_app_slot_t)confirmed;
                input.pending_slot = (mps_app_slot_t)pending;
                input.trial_started = trial != 0;
                input.app_a.image_size = 8;
                input.app_b.image_size = 0x20000;
                if (pending == 0)
                {
                    if (confirmed == 1) input.app_b.image_size = 0;
                    else input.app_a.image_size = 0;
                }
                CHECK(mps_boot_record_encode(&input, bytes, sizeof(bytes)));
                memset(&bytes[60], 0, 4);
                memcpy(snapshot, bytes, sizeof(bytes));
                CHECK(mps_boot_record_decode(bytes, sizeof(bytes), &output));
                CHECK(same_fields(&input, &output));
                CHECK(memcmp(snapshot, bytes, sizeof(bytes)) == 0);
                CHECK(output.record_crc32 == mps_crc32(bytes, 56));
                CHECK(output.commit_marker == MPS_BOOT_RECORD_COMMITTED);
            }
        }
    }
    return 0;
}

static int arguments(void)
{
    mps_boot_record_t input = fixture();
    mps_boot_record_t output;
    uint8_t bytes[64];
    uint8_t before[64];
    memset(bytes, 0xA5, sizeof(bytes));
    memcpy(before, bytes, sizeof(bytes));
    CHECK(!mps_boot_record_encode(NULL, bytes, sizeof(bytes)));
    CHECK(!mps_boot_record_encode(&input, NULL, sizeof(bytes)));
    CHECK(!mps_boot_record_encode(&input, bytes, 0));
    CHECK(!mps_boot_record_encode(&input, bytes, 63));
    CHECK(memcmp(before, bytes, sizeof(bytes)) == 0);
    committed_fixture(bytes);
    CHECK(rejected(NULL, 64) == 0);
    CHECK(!mps_boot_record_decode(bytes, 64, NULL));
    CHECK(rejected(bytes, 0) == 0);
    CHECK(rejected(bytes, 63) == 0);
    CHECK(rejected(bytes, 65) == 0);
    //真正的短数组不能被读取越界。
    uint8_t short_bytes[1] = {0};
    CHECK(!mps_boot_record_decode(short_bytes, sizeof(short_bytes), &output));
    return 0;
}

static int commit_marker(void)
{
    for (size_t programmed = 0; programmed < 4; programmed++)
    {
        uint8_t bytes[64];
        memcpy(bytes, golden, sizeof(bytes));
        memset(&bytes[60], 0, programmed);
        CHECK(rejected(bytes, sizeof(bytes)) == 0);
    }
    uint8_t bytes[64];
    mps_boot_record_t output;
    committed_fixture(bytes);
    CHECK(mps_boot_record_decode(bytes, sizeof(bytes), &output));
    return 0;
}

static int corruption(void)
{
    //遍历内容和CRC字段的每一位，共480次单bit破坏。
    for (size_t offset = 0; offset < 60; offset++)
    {
        for (unsigned int bit = 0; bit < 8; bit++)
        {
            uint8_t bytes[64];
            committed_fixture(bytes);
            bytes[offset] ^= (uint8_t)(1u << bit);
            CHECK(rejected(bytes, sizeof(bytes)) == 0);
        }
    }
    uint8_t erased[64];
    memset(erased, 0xFF, sizeof(erased));
    CHECK(rejected(erased, sizeof(erased)) == 0);
    return 0;
}

static int format_and_state(void)
{
    static const struct { size_t offset; uint8_t value; } invalid[] = {
        {0, 0}, {4, 2}, {5, 1}, {6, 63}, {7, 1},
        {44, 0}, {44, 3}, {44, 255}, {45, 3}, {45, 255},
        {46, 2}, {46, 255}, {45, 1}
    };
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++)
    {
        uint8_t bytes[64];
        committed_fixture(bytes);
        bytes[invalid[i].offset] = invalid[i].value;
        refresh_crc(bytes);
        CHECK(rejected(bytes, sizeof(bytes)) == 0);
    }
    for (size_t offset = 47; offset < 56; offset++)
    {
        uint8_t bytes[64];
        committed_fixture(bytes);
        bytes[offset] = 1;
        refresh_crc(bytes);
        CHECK(rejected(bytes, sizeof(bytes)) == 0);
    }
    uint8_t bytes[64];
    committed_fixture(bytes);
    bytes[45] = MPS_APP_SLOT_NONE;
    bytes[46] = 1;
    refresh_crc(bytes);
    CHECK(rejected(bytes, sizeof(bytes)) == 0);
    return 0;
}

static int image_ranges(void)
{
    static const struct { size_t offset; uint32_t value; } invalid[] = {
        {12, 0x08000000}, {12, 0x08040000}, {12, 0xFFFFFFFF},
        {28, 0}, {28, 0x08020000},
        {16, 0}, {16, 1}, {16, 7}, {16, 0x20001}, {16, UINT32_MAX},
        {32, 0}, {32, 1}, {32, 7}, {32, 0x20001}, {32, UINT32_MAX}
    };
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++)
    {
        uint8_t bytes[64];
        committed_fixture(bytes);
        write_u32(&bytes[invalid[i].offset], invalid[i].value);
        refresh_crc(bytes);
        CHECK(rejected(bytes, sizeof(bytes)) == 0);
    }
    //对称验证：B已确认时B不能为空，A待试运行时A不能为空。
    for (size_t empty_offset = 16; empty_offset <= 32; empty_offset += 16)
    {
        uint8_t bytes[64];
        committed_fixture(bytes);
        bytes[44] = MPS_APP_SLOT_B;
        bytes[45] = MPS_APP_SLOT_A;
        write_u32(&bytes[empty_offset], 0);
        refresh_crc(bytes);
        CHECK(rejected(bytes, sizeof(bytes)) == 0);
    }
    return 0;
}

int main(int argc, char **argv)
{
    static const struct { const char *name; int (*run)(void); } tests[] = {
        {"wire_format", wire_format}, {"round_trip", round_trip},
        {"arguments", arguments}, {"commit_marker", commit_marker},
        {"corruption", corruption}, {"format_and_state", format_and_state},
        {"image_ranges", image_ranges}
    };
    if (argc != 2) return 2;
    for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i++)
    {
        if (strcmp(argv[1], tests[i].name) == 0)
        {
            int result = tests[i].run();
            if (result == 0) printf("PASS boot_record_%s\n", tests[i].name);
            return result;
        }
    }
    return 2;
}
