/**
 * @file    test_ecg_waveform.c
 * @brief   波形换算：4:1 抽点、125 列右进左出、纵向满量程、无效样本留空。
 */
#include "test_util.h"
#include "ecg_waveform.h"

#include <string.h>

static void push_one(int32_t uv, uint8_t flags)
{
    ecg_sample_t s;

    memset(&s, 0, sizeof(s));
    s.uv = uv;
    s.flags = flags;
    ecg_waveform_push_sample(&s);
}

/* 每 4 个样本才产生一列：重复送入同一个点即可把“第 4 个样本”作为列值。 */
static void feed_point(int32_t uv, uint8_t flags)
{
    uint8_t i;

    for (i = 0u; i < (uint8_t)ECG_WAVEFORM_DECIMATION; ++i) {
        push_one(uv, flags);
    }
}

static void test_decimation(void)
{
    uint8_t last = (uint8_t)(ECG_WAVEFORM_COLUMNS - 1u);
    uint8_t before = (uint8_t)(ECG_WAVEFORM_COLUMNS - 2u);

    ecg_waveform_init();
    push_one(0, 0u);
    push_one(0, 0u);
    push_one(0, 0u);
    TEST_ASSERT_EQ_I32(-1, ecg_waveform_column(last));

    /* 第 4 个样本才产生一列，且只产生这一列 */
    push_one(0, 0u);
    TEST_ASSERT_EQ_I32((int32_t)ECG_WAVEFORM_ZERO_Y, ecg_waveform_column(last));
    TEST_ASSERT_EQ_I32(-1, ecg_waveform_column(before));
}

static void test_shift_out_oldest(void)
{
    uint16_t i;

    ecg_waveform_init();

    /* 最旧一列放在顶部边缘，随后 124 列全部为 0 µV（中线） */
    feed_point((int32_t)ECG_WAVEFORM_FULL_SCALE_UV * 10, 0u);
    for (i = 1u; i < (uint16_t)ECG_WAVEFORM_COLUMNS; ++i) {
        feed_point(0, 0u);
    }
    TEST_ASSERT_EQ_I32(0, ecg_waveform_column(0u));
    TEST_ASSERT_EQ_I32((int32_t)ECG_WAVEFORM_ZERO_Y,
                       ecg_waveform_column((uint8_t)(ECG_WAVEFORM_COLUMNS - 1u)));

    /* 满 125 列后再来一列：最旧一列移出，新列从右侧进入 */
    feed_point(0, 0u);
    TEST_ASSERT_EQ_I32((int32_t)ECG_WAVEFORM_ZERO_Y, ecg_waveform_column(0u));
    TEST_ASSERT_EQ_I32((int32_t)ECG_WAVEFORM_ZERO_Y,
                       ecg_waveform_column((uint8_t)(ECG_WAVEFORM_COLUMNS - 1u)));
}

static void test_clamp_to_edges(void)
{
    uint8_t last = (uint8_t)(ECG_WAVEFORM_COLUMNS - 1u);

    ecg_waveform_init();
    feed_point((int32_t)ECG_WAVEFORM_FULL_SCALE_UV * 10, 0u);
    TEST_ASSERT_EQ_I32(0, ecg_waveform_column(last));

    ecg_waveform_init();
    feed_point(-(int32_t)ECG_WAVEFORM_FULL_SCALE_UV * 10, 0u);
    TEST_ASSERT_EQ_I32((int32_t)(ECG_WAVEFORM_HEIGHT - 1u), ecg_waveform_column(last));
}

static void test_invalid_samples_blank_then_resume(void)
{
    uint8_t last = (uint8_t)(ECG_WAVEFORM_COLUMNS - 1u);

    ecg_waveform_init();

    feed_point(0, 0u);
    TEST_ASSERT_EQ_I32((int32_t)ECG_WAVEFORM_ZERO_Y, ecg_waveform_column(last));

    /* 饱和与导联脱落期间对应列留空，不贴边冒充波形 */
    feed_point(0, ECG_SAMPLE_FLAG_SATURATED);
    TEST_ASSERT_EQ_I32(-1, ecg_waveform_column(last));
    feed_point(0, ECG_SAMPLE_FLAG_LEAD_OFF);
    TEST_ASSERT_EQ_I32(-1, ecg_waveform_column(last));

    /* 恢复后继续画 */
    feed_point((int32_t)ECG_WAVEFORM_FULL_SCALE_UV, 0u);
    TEST_ASSERT_EQ_I32(0, ecg_waveform_column(last));
}

static void test_uv_to_y_mapping(void)
{
    uint8_t last = (uint8_t)(ECG_WAVEFORM_COLUMNS - 1u);

    ecg_waveform_init();
    feed_point(0, 0u);
    TEST_ASSERT_EQ_I32((int32_t)ECG_WAVEFORM_ZERO_Y, ecg_waveform_column(last));

    ecg_waveform_init();
    feed_point((int32_t)ECG_WAVEFORM_FULL_SCALE_UV, 0u);
    TEST_ASSERT_EQ_I32(0, ecg_waveform_column(last));

    ecg_waveform_init();
    feed_point(-(int32_t)ECG_WAVEFORM_FULL_SCALE_UV, 0u);
    TEST_ASSERT_EQ_I32((int32_t)(ECG_WAVEFORM_HEIGHT - 1u), ecg_waveform_column(last));

    ecg_waveform_init();
    feed_point((int32_t)ECG_WAVEFORM_FULL_SCALE_UV / 2, 0u);
    TEST_ASSERT_EQ_I32((int32_t)(ECG_WAVEFORM_ZERO_Y - ECG_WAVEFORM_HEIGHT / 2u / 2u),
                       ecg_waveform_column(last));
}

static void test_column_bounds(void)
{
    ecg_waveform_init();
    TEST_ASSERT_EQ_I32(-1, ecg_waveform_column((uint8_t)ECG_WAVEFORM_COLUMNS));
    TEST_ASSERT_EQ_I32(-1, ecg_waveform_column(255u));
}

void test_ecg_waveform_run(void)
{
    test_decimation();
    test_shift_out_oldest();
    test_clamp_to_edges();
    test_invalid_samples_blank_then_resume();
    test_uv_to_y_mapping();
    test_column_bounds();
}