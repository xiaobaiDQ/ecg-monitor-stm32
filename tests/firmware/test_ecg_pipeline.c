/**
 * @file    test_ecg_pipeline.c
 * @brief   采样管道：换算、环形缓冲、溢出恢复、脱落滞回、饱和标记。
 */
#include "test_util.h"
#include "ecg_pipeline.h"
#include "hr_detector.h"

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

static void test_uv_entry_shares_ring(void)
{
    uint8_t raw[9];
    ecg_sample_t s;

    ecg_pipeline_init();
    TEST_ASSERT(ecg_pipeline_push_uv_from_isr(1234, false));
    make_frame(raw, 1000);
    TEST_ASSERT(ecg_pipeline_push_from_isr(raw));

    TEST_ASSERT_EQ_U32(2u, ecg_pipeline_count());
    TEST_ASSERT_EQ_U32(2u, ecg_pipeline_total_samples());

    /* 两个入口按写入顺序共用同一缓冲与全局序号 */
    TEST_ASSERT(ecg_pipeline_pop(&s));
    TEST_ASSERT_EQ_I32(1234, s.uv);
    TEST_ASSERT_EQ_U32(0u, s.index);
    TEST_ASSERT_EQ_U8(0u, s.flags);

    TEST_ASSERT(ecg_pipeline_pop(&s));
    TEST_ASSERT_EQ_I32(48, s.uv);
    TEST_ASSERT_EQ_U32(1u, s.index);
    TEST_ASSERT_EQ_U8(0u, s.flags);
}

static void test_uv_entry_saturation_and_hr(void)
{
    ecg_sample_t s;
    uint16_t hr_x10 = 0u;
    uint16_t rr_ms = 0u;
    bool valid = false;
    uint8_t all_ok = 1u;
    uint32_t i;

    ecg_pipeline_init();
    TEST_ASSERT(ecg_pipeline_push_uv_from_isr(500000, true));
    TEST_ASSERT(ecg_pipeline_push_uv_from_isr(-500000, false));

    TEST_ASSERT(ecg_pipeline_pop(&s));
    TEST_ASSERT_EQ_I32(500000, s.uv);
    TEST_ASSERT((s.flags & ECG_SAMPLE_FLAG_SATURATED) != 0u);

    TEST_ASSERT(ecg_pipeline_pop(&s));
    TEST_ASSERT_EQ_I32(-500000, s.uv);
    TEST_ASSERT((s.flags & ECG_SAMPLE_FLAG_SATURATED) == 0u);

    /* 饱和样本即使幅度很大也不得参与心率峰值判定 */
    hr_detector_init();
    for (i = 0u; i < 3000u; ++i) {
        int32_t uv = ((i & 1u) != 0u) ? 550000 : -550000;

        if (!ecg_pipeline_push_uv_from_isr(uv, true)) {
            all_ok = 0u;
        }
        if (!ecg_pipeline_pop(&s)) {
            all_ok = 0u;
        } else {
            if ((s.flags & ECG_SAMPLE_FLAG_SATURATED) == 0u) {
                all_ok = 0u;
            }
            hr_detector_feed(&s);
        }
    }
    TEST_ASSERT(all_ok != 0u);
    TEST_ASSERT(!hr_detector_get(&hr_x10, &rr_ms, &valid));
    TEST_ASSERT_EQ_U16(ECG_HR_INVALID, hr_x10);
}

static void test_uv_entry_shared_overflow(void)
{
    uint8_t raw[9];
    ecg_sample_t s;
    uint16_t i;

    ecg_pipeline_init();
    for (i = 0u; i < ECG_PIPELINE_CAPACITY; ++i) {
        TEST_ASSERT(ecg_pipeline_push_uv_from_isr((int32_t)i, false));
    }

    /* µV 入口写满后，24 bit 入口同样看到溢出并累加同一个计数 */
    make_frame(raw, 5);
    TEST_ASSERT(!ecg_pipeline_push_from_isr(raw));
    TEST_ASSERT_EQ_U32(1u, ecg_pipeline_overflow_count());
    TEST_ASSERT(ecg_pipeline_take_overflow_flag());

    TEST_ASSERT(ecg_pipeline_pop(&s));
    TEST_ASSERT(ecg_pipeline_push_from_isr(raw));
    TEST_ASSERT_EQ_U32(1u, ecg_pipeline_overflow_count());
    TEST_ASSERT(!ecg_pipeline_take_overflow_flag());

    /* 两个入口共用的粘滞标志在再次溢出时重新置位 */
    make_frame(raw, 6);
    TEST_ASSERT(!ecg_pipeline_push_from_isr(raw));
    TEST_ASSERT_EQ_U32(2u, ecg_pipeline_overflow_count());
    TEST_ASSERT(ecg_pipeline_take_overflow_flag());
}

static void test_uv_entry_lead_off_debounce(void)
{
    ecg_sample_t s;
    uint16_t i;

    ecg_pipeline_init();
    ecg_pipeline_note_lead_off(true);
    for (i = 0u; i < ECG_PIPELINE_LEAD_OFF_CONFIRM_SAMPLES - 1u; ++i) {
        TEST_ASSERT(ecg_pipeline_push_uv_from_isr(100, false));
    }
    TEST_ASSERT(!ecg_pipeline_lead_off());

    TEST_ASSERT(ecg_pipeline_push_uv_from_isr(100, false));
    TEST_ASSERT(ecg_pipeline_lead_off());

    /* 脱落期间入环的样本带 LEAD_OFF 位 */
    for (i = 0u; i < ECG_PIPELINE_LEAD_OFF_CONFIRM_SAMPLES; ++i) {
        TEST_ASSERT(ecg_pipeline_pop(&s));
    }
    TEST_ASSERT_EQ_U8(ECG_SAMPLE_FLAG_LEAD_OFF, s.flags);

    /* 恢复仍需连续 250 个样本 */
    ecg_pipeline_note_lead_off(false);
    for (i = 0u; i < ECG_PIPELINE_LEAD_OFF_RECOVER_SAMPLES - 1u; ++i) {
        TEST_ASSERT(ecg_pipeline_push_uv_from_isr(100, false));
    }
    TEST_ASSERT(ecg_pipeline_lead_off());
    TEST_ASSERT(ecg_pipeline_push_uv_from_isr(100, false));
    TEST_ASSERT(!ecg_pipeline_lead_off());
}

void test_ecg_pipeline_run(void)
{
    test_raw24_conversion();
    test_ring_and_overflow();
    test_lead_off_hysteresis();
    test_saturation_flag();
    test_uv_entry_shares_ring();
    test_uv_entry_saturation_and_hr();
    test_uv_entry_shared_overflow();
    test_uv_entry_lead_off_debounce();
}