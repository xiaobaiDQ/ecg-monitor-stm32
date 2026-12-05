/**
 * @file    test_record_store.c
 * @brief   记录块：64 B 文件头、满块/尾块字节布局、CRC、写失败、文件名分配。
 *
 * 主机端没有 SD 卡与 FatFs：用注入的 write 回调（内存 sink）代替真实的
 * f_write，验证“先写 64 B 文件头、再写 512 B 数据块”的顺序和字节内容；
 * 文件名存在性用内存里的编号前缀判断代替 f_stat。FatFs 与 SPI 驱动的时序
 * 只能在真机验证。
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
    uint32_t lens[16];     /* 每次写回调的长度，用于校验写顺序 */
    uint32_t calls;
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

    if (sink->calls < (uint32_t)(sizeof(sink->lens) / sizeof(sink->lens[0]))) {
        sink->lens[sink->calls] = len;
    }
    ++sink->calls;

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

    /* 写顺序：先 64 B 文件头，再 512 B 数据块。 */
    TEST_ASSERT_EQ_U32(2u, sink.calls);
    TEST_ASSERT_EQ_U32(RECORD_STORE_HEADER_BYTES, sink.lens[0]);
    TEST_ASSERT_EQ_U32(RECORD_STORE_BLOCK_BYTES, sink.lens[1]);

    TEST_ASSERT(record_store_stop());
    TEST_ASSERT_EQ_U32(2u, sink.calls);   /* 满块停止时不再补尾块 */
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

typedef struct {
    uint32_t max_present;
    uint32_t error_at;   /* 0=不模拟；>0 时编号 >= error_at 返回读写错误 */
    uint32_t calls;
} name_ctx_t;

static uint32_t name_number(const char *name)
{
    return ((uint32_t)(name[3] - '0') * 1000u) +
           ((uint32_t)(name[4] - '0') * 100u) +
           ((uint32_t)(name[5] - '0') * 10u) +
           (uint32_t)(name[6] - '0');
}

static record_store_name_status_t name_exists_prefix(void *ctx, const char *name)
{
    name_ctx_t *c = (name_ctx_t *)ctx;
    uint32_t n;

    if ((c == 0) || (name == 0)) {
        return RECORD_STORE_NAME_TAKEN;
    }

    ++c->calls;
    n = name_number(name);
    if ((c->error_at != 0u) && (n >= c->error_at)) {
        return RECORD_STORE_NAME_ERROR;
    }
    return (n <= c->max_present) ? RECORD_STORE_NAME_TAKEN
                                 : RECORD_STORE_NAME_FREE;
}

static void test_sd_state_priority(void)
{
    /* 写失败优先：卡仍挂载也必须报 ERROR，避免界面上把“写超时/卡满”显示成无卡。 */
    TEST_ASSERT_EQ_U32(SD_ERROR, record_store_sd_state(true, true));
    TEST_ASSERT_EQ_U32(SD_ERROR, record_store_sd_state(false, true));
    TEST_ASSERT_EQ_U32(SD_IDLE, record_store_sd_state(true, false));
    TEST_ASSERT_EQ_U32(SD_NO_CARD, record_store_sd_state(false, false));
}

static void test_filename_numbering(void)
{
    char name[RECORD_STORE_NAME_BYTES];
    uint32_t number = 0u;
    name_ctx_t ctx;

    TEST_ASSERT(record_store_format_name(1u, name, sizeof(name)));
    TEST_ASSERT(memcmp(name, "ECG0001.ECG", 12u) == 0);

    TEST_ASSERT(record_store_format_name(42u, name, sizeof(name)));
    TEST_ASSERT(memcmp(name, "ECG0042.ECG", 12u) == 0);

    TEST_ASSERT(record_store_format_name(9999u, name, sizeof(name)));
    TEST_ASSERT(memcmp(name, "ECG9999.ECG", 12u) == 0);

    /* 编号越界、缓冲过小、空指针都必须拒绝 */
    TEST_ASSERT(!record_store_format_name(0u, name, sizeof(name)));
    TEST_ASSERT(!record_store_format_name(10000u, name, sizeof(name)));
    TEST_ASSERT(!record_store_format_name(1u, name, RECORD_STORE_NAME_BYTES - 1u));
    TEST_ASSERT(!record_store_format_name(1u, 0, sizeof(name)));

    /* 空卡：从 0001 开始 */
    memset(&ctx, 0, sizeof(ctx));
    ctx.max_present = 0u;
    TEST_ASSERT(record_store_pick_filename(name_exists_prefix, &ctx,
                                           name, sizeof(name), &number));
    TEST_ASSERT_EQ_U32(1u, number);
    TEST_ASSERT(memcmp(name, "ECG0001.ECG", 12u) == 0);
    TEST_ASSERT_EQ_U32(1u, ctx.calls);

    /* 已有 0001、0002：选 0003 */
    memset(&ctx, 0, sizeof(ctx));
    ctx.max_present = 2u;
    TEST_ASSERT(record_store_pick_filename(name_exists_prefix, &ctx,
                                           name, sizeof(name), &number));
    TEST_ASSERT_EQ_U32(3u, number);
    TEST_ASSERT(memcmp(name, "ECG0003.ECG", 12u) == 0);
    TEST_ASSERT_EQ_U32(3u, ctx.calls);

    /* 编号用尽：0001~9999 全部存在时返回失败 */
    memset(&ctx, 0, sizeof(ctx));
    ctx.max_present = 9999u;
    TEST_ASSERT(!record_store_pick_filename(name_exists_prefix, &ctx,
                                            name, sizeof(name), NULL));
    TEST_ASSERT_EQ_U32(9999u, ctx.calls);

    /* 扫描中遇到读写错误：必须立即停止，而不是把其后编号都当“已占用”。 */
    memset(&ctx, 0, sizeof(ctx));
    ctx.max_present = 4u;
    ctx.error_at = 5u;
    number = 0u;
    TEST_ASSERT(!record_store_pick_filename(name_exists_prefix, &ctx,
                                            name, sizeof(name), &number));
    TEST_ASSERT_EQ_U32(5u, ctx.calls);   /* 只查到出错的那一个编号 */
    TEST_ASSERT_EQ_U32(0u, number);      /* 失败时不输出编号 */

    /* 第一个编号就出错：一次调用即返回失败。 */
    memset(&ctx, 0, sizeof(ctx));
    ctx.error_at = 1u;
    TEST_ASSERT(!record_store_pick_filename(name_exists_prefix, &ctx,
                                            name, sizeof(name), NULL));
    TEST_ASSERT_EQ_U32(1u, ctx.calls);

    /* 参数保护：回调/输出为空 */
    memset(&ctx, 0, sizeof(ctx));
    TEST_ASSERT(!record_store_pick_filename(0, &ctx, name, sizeof(name), NULL));
    TEST_ASSERT(!record_store_pick_filename(name_exists_prefix, &ctx,
                                            0, sizeof(name), NULL));
    TEST_ASSERT(!record_store_pick_filename(name_exists_prefix, &ctx,
                                            name, 11u, NULL));
}

void test_record_store_run(void)
{
    test_header_layout();
    test_full_block();
    test_partial_block_and_padding();
    test_write_failure();
    test_sd_state_priority();
    test_filename_numbering();
}