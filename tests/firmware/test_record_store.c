/**
 * @file    test_record_store.c
 * @brief   记录块：64 B 文件头、满块/尾块字节布局、CRC、写失败故障路径。
 */
#include "test_util.h"
#include "record_store.h"
#include "crc16_modbus.h"

#include <string.h>

typedef struct {
    uint8_t  data[4096];
    uint32_t len;
    bool     fail_all;
    uint32_t fail_after;   /* 已写字节数达到该值后返回失败 */
} mem_sink_t;

static bool sink_write(void *ctx, const uint8_t *data, uint32_t len)
{
    mem_sink_t *sink = (mem_sink_t *)ctx;

    if (sink == 0) {
        return false;
    }
    if (sink->fail_all || (sink->len >= sink->fail_after)) {
        return false;
    }
    if ((sink->len + len) > (uint32_t)sizeof(sink->data)) {
        return false;
    }

    memcpy(&sink->data[sink->len], data, len);
    sink->len += len;
    return true;
}

static int32_t get_s24le(const uint8_t *p)
{
    uint32_t u = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);

    if ((u & 0x00800000u) != 0u) {
        return (int32_t)((int64_t)u - 0x01000000ll);
    }
    return (int32_t)u;
}

static uint32_t get_u32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t get_u16le(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static void test_header_layout(void)
{
    mem_sink_t sink;

    memset(&sink, 0, sizeof(sink));
    sink.fail_after = 0xFFFFFFFFu;
    TEST_ASSERT(record_store_init(sink_write, &sink));
    TEST_ASSERT(record_store_start(1234u));

    TEST_ASSERT_EQ_U32(RECORD_STORE_HEADER_BYTES, sink.len);
    TEST_ASSERT(memcmp(sink.data, "ECG1", 4u) == 0);
    TEST_ASSERT_EQ_U16(1u, get_u16le(&sink.data[4]));
    TEST_ASSERT_EQ_U16(64u, get_u16le(&sink.data[6]));
    TEST_ASSERT_EQ_U32(500u, get_u32le(&sink.data[8]));
    TEST_ASSERT_EQ_U32(1234u, get_u32le(&sink.data[12]));
    TEST_ASSERT_EQ_U16(0x0001u, get_u16le(&sink.data[16]));
    TEST_ASSERT_EQ_U8(6u, sink.data[18]);

    /* reserved 45 B 必须为 0 */
    {
        uint32_t i;
        bool all_zero = true;
        for (i = 19u; i < RECORD_STORE_HEADER_BYTES; ++i) {
            if (sink.data[i] != 0u) {
                all_zero = false;
            }
        }
        TEST_ASSERT(all_zero);
    }

    TEST_ASSERT(record_store_stop());
    TEST_ASSERT_EQ_U32(RECORD_STORE_HEADER_BYTES, sink.len);
}

static void test_full_block(void)
{
    mem_sink_t sink;
    ecg_sample_t s;
    uint16_t i;
    uint8_t *blk;
    uint16_t crc;

    memset(&sink, 0, sizeof(sink));
    sink.fail_after = 0xFFFFFFFFu;
    TEST_ASSERT(record_store_init(sink_write, &sink));
    TEST_ASSERT(record_store_start(0u));
    record_store_set_context(720u, 0x0003u);

    for (i = 0u; i < RECORD_STORE_BLOCK_SAMPLES; ++i) {
        s.index = 1000u + i;
        s.uv = (int32_t)i * 3 - 500;
        s.flags = 0u;
        TEST_ASSERT(record_store_feed(&s));
    }

    TEST_ASSERT_EQ_U32(RECORD_STORE_HEADER_BYTES + RECORD_STORE_BLOCK_BYTES, sink.len);
    blk = &sink.data[RECORD_STORE_HEADER_BYTES];
    TEST_ASSERT(memcmp(blk, "EB01", 4u) == 0);
    TEST_ASSERT_EQ_U32(0u, get_u32le(&blk[4]));
    TEST_ASSERT_EQ_U32(1000u, get_u32le(&blk[8]));
    TEST_ASSERT_EQ_U16(160u, get_u16le(&blk[12]));
    TEST_ASSERT_EQ_U16(0x0003u, get_u16le(&blk[14]));
    TEST_ASSERT_EQ_U16(720u, get_u16le(&blk[16]));
    TEST_ASSERT_EQ_I32(-500, get_s24le(&blk[28]));
    TEST_ASSERT_EQ_I32(-497, get_s24le(&blk[28 + 3 * 1]));
    TEST_ASSERT_EQ_I32((int32_t)159 * 3 - 500, get_s24le(&blk[28 + 3 * 159]));
    TEST_ASSERT_EQ_U16(0u, get_u16le(&blk[510]));

    crc = crc16_modbus(blk, 508u);
    TEST_ASSERT_EQ_U16(crc, get_u16le(&blk[508]));
    TEST_ASSERT_EQ_U32(1u, record_store_block_count());

    TEST_ASSERT(record_store_stop());
}

static void test_partial_block_and_padding(void)
{
    mem_sink_t sink;
    ecg_sample_t s;
    uint16_t i;
    uint8_t *blk;
    bool tail_zero = true;
    uint16_t crc;

    memset(&sink, 0, sizeof(sink));
    sink.fail_after = 0xFFFFFFFFu;
    TEST_ASSERT(record_store_init(sink_write, &sink));
    TEST_ASSERT(record_store_start(0u));
    record_store_set_context(650u, 0x0001u);

    for (i = 0u; i < 10u; ++i) {
        s.index = 2000u + i;
        s.uv = 100;
        s.flags = 0u;
        TEST_ASSERT(record_store_feed(&s));
    }
    TEST_ASSERT(record_store_stop());

    TEST_ASSERT_EQ_U32(RECORD_STORE_HEADER_BYTES + RECORD_STORE_BLOCK_BYTES, sink.len);
    blk = &sink.data[RECORD_STORE_HEADER_BYTES];
    TEST_ASSERT_EQ_U16(10u, get_u16le(&blk[12]));
    TEST_ASSERT_EQ_U32(2000u, get_u32le(&blk[8]));
    TEST_ASSERT_EQ_U16(650u, get_u16le(&blk[16]));
    TEST_ASSERT_EQ_U16(0x0001u, get_u16le(&blk[14]));

    for (i = 10u; i < RECORD_STORE_BLOCK_SAMPLES; ++i) {
        if (get_s24le(&blk[28u + 3u * (uint32_t)i]) != 0) {
            tail_zero = false;
        }
    }
    TEST_ASSERT(tail_zero);

    crc = crc16_modbus(blk, 508u);
    TEST_ASSERT_EQ_U16(crc, get_u16le(&blk[508]));
}

static void test_write_failure(void)
{
    mem_sink_t sink;
    ecg_sample_t s;
    uint16_t i;
    bool last_ok = true;

    /* 文件头写成功，第一个数据块写失败 */
    memset(&sink, 0, sizeof(sink));
    sink.fail_after = RECORD_STORE_HEADER_BYTES;
    TEST_ASSERT(record_store_init(sink_write, &sink));
    TEST_ASSERT(record_store_start(0u));
    TEST_ASSERT(!record_store_has_error());

    for (i = 0u; i < RECORD_STORE_BLOCK_SAMPLES; ++i) {
        s.index = i;
        s.uv = 0;
        s.flags = 0u;
        last_ok = record_store_feed(&s);
    }
    TEST_ASSERT(!last_ok);
    TEST_ASSERT(record_store_has_error());
    TEST_ASSERT(!record_store_active());
    TEST_ASSERT_EQ_U32(0u, record_store_block_count());
    TEST_ASSERT(!record_store_stop());

    /* 文件头本身写失败：启动必须返回 false */
    memset(&sink, 0, sizeof(sink));
    sink.fail_all = true;
    TEST_ASSERT(record_store_init(sink_write, &sink));
    TEST_ASSERT(!record_store_start(0u));
    TEST_ASSERT(record_store_has_error());

    /* 未 start 时 feed 必须拒绝 */
    memset(&sink, 0, sizeof(sink));
    sink.fail_after = 0xFFFFFFFFu;
    TEST_ASSERT(record_store_init(sink_write, &sink));
    s.index = 0u;
    s.uv = 0;
    s.flags = 0u;
    TEST_ASSERT(!record_store_feed(&s));
}

void test_record_store_run(void)
{
    test_header_layout();
    test_full_block();
    test_partial_block_and_padding();
    test_write_failure();
}