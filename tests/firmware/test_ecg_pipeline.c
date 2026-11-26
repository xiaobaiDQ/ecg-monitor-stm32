/**
 * @file    test_ecg_pipeline.c
 * @brief   采样管道：换算、环形缓冲、溢出恢复、脱落滞回、饱和标记。
 */
#include "test_util.h"
#include "ecg_pipeline.h"

#include <string.h>

static void make_frame(uint8_t raw[9], int32_t code)
{
    uint32_t u = (uint32_t)code & 0x00FFFFFFu;

    memset(raw, 0, 9u);
    raw[3] = (uint8_t)(u & 0xFFu);
    raw[4] = (uint8_t)((u >> 8) & 0xFFu);
    raw[5] = (uint8_t)((u >> 16) & 0xFFu);
}

static void test_raw24_conversion(void)
{
    /* V2 第 6.1 节：1 LSB = 0.0481 µV，整数运算 code*481/10000 */
    static const uint8_t zero[3] = { 0x00, 0x00, 0x00 };
    static const uint8_t plus_1000[3] = { 0xE8, 0x03, 0x00 };
    static const uint8_t minus_1000[3] = { 0x18, 0xFC, 0xFF };
    static const uint8_t plus_full[3] = { 0xFF, 0xFF, 0x7F };
    static const uint8_t minus_full[3] = { 0x00, 0x00, 0x80 };

    TEST_ASSERT_EQ_I32(0, raw24_to_code(zero));
    TEST_ASSERT_EQ_I32(0, raw24_to_uv(zero));

    TEST_ASSERT_EQ_I32(1000, raw24_to_code(plus_1000));
    TEST_ASSERT_EQ_I32(48, raw24_to_uv(plus_1000));

    TEST_ASSERT_EQ_I32(-1000, raw24_to_code(minus_1000));
    TEST_ASSERT_EQ_I32(-48, raw24_to_uv(minus_1000));

    /* 满量程 ±8388607：按 0.0481 µV/LSB 整数换算 */
    TEST_ASSERT_EQ_I32(8388607, raw24_to_code(plus_full));
    TEST_ASSERT_EQ_I32(403491, raw24_to_uv(plus_full));
    TEST_ASSERT_EQ_I32(-8388608, raw24_to_code(minus_full));
    TEST_ASSERT_EQ_I32(-403492, raw24_to_uv(minus_full));

    /* 零点换算必须严格为 0，不允许把零漂伪装成小信号 */
    TEST_ASSERT_EQ_I32(0, raw24_to_uv(zero));
}

static void test_ring_and_overflow(void)
{
    uint8_t raw[9];
    ecg_sample_t s;
    uint16_t i;

    ecg_pipeline_init();
    TEST_ASSERT_EQ_U32(0u, ecg_pipeline_count());

    make_frame(raw, 1000);
    TEST_ASSERT(ecg_pipeline_push_from_isr(raw));
    TEST_ASSERT_EQ_U32(1u, ecg_pipeline_count());
    TEST_ASSERT(ecg_pipeline_pop(&s));
    TEST_ASSERT_EQ_I32(48, s.uv);
    TEST_ASSERT_EQ_U32(0u, s.index);

    /* 灌满 512 样本后第 513 个被丢弃，计数与粘滞标志各 +1 */
    ecg_pipeline_init();
    for (i = 0u; i < ECG_PIPELINE_CAPACITY; ++i) {
        make_frame(raw, (int32_t)i);
        TEST_ASSERT(ecg_pipeline_push_from_isr(raw));
    }
    TEST_ASSERT_EQ_U32(ECG_PIPELINE_CAPACITY, ecg_pipeline_count());
    TEST_ASSERT(!ecg_pipeline_push_from_isr(raw));
    TEST_ASSERT_EQ_U32(1u, ecg_pipeline_overflow_count());
    TEST_ASSERT(ecg_pipeline_take_overflow_flag());
    TEST_ASSERT(!ecg_pipeline_take_overflow_flag());

    /* 消费完旧样本后缓冲自动恢复；被丢弃样本造成的序号空洞可见 */
    for (i = 0u; i < ECG_PIPELINE_CAPACITY; ++i) {
        TEST_ASSERT(ecg_pipeline_pop(&s));
    }
    TEST_ASSERT_EQ_U32(ECG_PIPELINE_CAPACITY - 1u, s.index);
    make_frame(raw, 7);
    TEST_ASSERT(ecg_pipeline_push_from_isr(raw));
    TEST_ASSERT(ecg_pipeline_pop(&s));
    TEST_ASSERT_EQ_U32((uint32_t)ECG_PIPELINE_CAPACITY + 1u, s.index);
    TEST_ASSERT_EQ_U32(0u, ecg_pipeline_count());
}

static void test_lead_off_hysteresis(void)
{
    uint8_t raw[9];
    ecg_sample_t s;
    uint16_t i;

    ecg_pipeline_init();
    make_frame(raw, 100);

    /* 连续 25 个样本（50 ms @500 SPS）才置脱落 */
    ecg_pipeline_note_lead_off(true);
    for (i = 0u; i < ECG_PIPELINE_LEAD_OFF_CONFIRM_SAMPLES - 1u; ++i) {
        TEST_ASSERT(ecg_pipeline_push_from_isr(raw));
    }
    TEST_ASSERT(!ecg_pipeline_lead_off());
    TEST_ASSERT(ecg_pipeline_push_from_isr(raw));
    TEST_ASSERT(ecg_pipeline_lead_off());

    /* 中间抖动一次不改变状态 */
    ecg_pipeline_note_lead_off(false);
    TEST_ASSERT(ecg_pipeline_push_from_isr(raw));
    ecg_pipeline_note_lead_off(true);
    TEST_ASSERT(ecg_pipeline_push_from_isr(raw));
    TEST_ASSERT(ecg_pipeline_lead_off());

    /* 恢复需连续 250 个样本（500 ms） */
    ecg_pipeline_note_lead_off(false);
    for (i = 0u; i < ECG_PIPELINE_LEAD_OFF_RECOVER_SAMPLES - 1u; ++i) {
        TEST_ASSERT(ecg_pipeline_push_from_isr(raw));
    }
    TEST_ASSERT(ecg_pipeline_lead_off());
    TEST_ASSERT(ecg_pipeline_push_from_isr(raw));
    TEST_ASSERT(!ecg_pipeline_lead_off());

    /* 脱落期间的样本必须带 flags 原始证据 */
    ecg_pipeline_init();
    ecg_pipeline_note_lead_off(true);
    for (i = 0u; i < ECG_PIPELINE_LEAD_OFF_CONFIRM_SAMPLES; ++i) {
        TEST_ASSERT(ecg_pipeline_push_from_isr(raw));
    }
    for (i = 0u; i < ECG_PIPELINE_LEAD_OFF_CONFIRM_SAMPLES; ++i) {
        TEST_ASSERT(ecg_pipeline_pop(&s));
    }
    TEST_ASSERT_EQ_U8(ECG_SAMPLE_FLAG_LEAD_OFF, s.flags);

    /* 恢复后新样本不再带脱落位 */
    ecg_pipeline_init();
    make_frame(raw, 100);
    TEST_ASSERT(ecg_pipeline_push_from_isr(raw));
    TEST_ASSERT(ecg_pipeline_pop(&s));
    TEST_ASSERT_EQ_U8(0u, s.flags);
}

static void test_saturation_flag(void)
{
    uint8_t raw[9];
    ecg_sample_t s;

    ecg_pipeline_init();
    make_frame(raw, 8388600);
    TEST_ASSERT(ecg_pipeline_push_from_isr(raw));
    make_frame(raw, -8388600);
    TEST_ASSERT(ecg_pipeline_push_from_isr(raw));
    make_frame(raw, 8388599);
    TEST_ASSERT(ecg_pipeline_push_from_isr(raw));

    TEST_ASSERT(ecg_pipeline_pop(&s));
    TEST_ASSERT((s.flags & ECG_SAMPLE_FLAG_SATURATED) != 0u);
    TEST_ASSERT(ecg_pipeline_pop(&s));
    TEST_ASSERT((s.flags & ECG_SAMPLE_FLAG_SATURATED) != 0u);
    TEST_ASSERT(ecg_pipeline_pop(&s));
    TEST_ASSERT((s.flags & ECG_SAMPLE_FLAG_SATURATED) == 0u);
}

void test_ecg_pipeline_run(void)
{
    test_raw24_conversion();
    test_ring_and_overflow();
    test_lead_off_hysteresis();
    test_saturation_flag();
}