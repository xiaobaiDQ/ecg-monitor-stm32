/**
 * @file    test_hr_detector.c
 * @brief   合成 QRS 波形注入：60/90/120 BPM 误差 ≤ ±5 BPM；5 s 无信号判无效。
 *
 * 说明：本测试使用确定性的合成三角 QRS + T 波 + 基线漂移 + 小噪声，
 * 只验证算法在理想输入下的量纲与状态迁移，不代替 V2 第 10.1 节的真机比对（T-03/T-04）。
 */
#include "test_util.h"
#include "hr_detector.h"
#include "ecg_notch.h"
#include "board_config.h"

static uint32_t s_noise_seed;

static int32_t synth_sample(uint32_t n, uint32_t period)
{
    int32_t v = 0;
    uint32_t phase = n % period;

    /* QRS：80 ms 三角波，峰值 1000 µV */
    if (phase < 40u) {
        int32_t dist = (int32_t)phase - 20;
        if (dist < 0) {
            dist = -dist;
        }
        v += 1000 - (1000 * dist) / 20;
    }

    /* T 波：相位 120~200，峰值 120 µV（避免把 T 波当 R 波） */
    if ((phase >= 120u) && (phase < 200u)) {
        int32_t dist = (int32_t)phase - 160;
        if (dist < 0) {
            dist = -dist;
        }
        v += 120 - (120 * dist) / 40;
    }

    /* 基线漂移：0.5 Hz 三角，±20 µV */
    v += (int32_t)((n % 1000u) / 25u) - 20;

    /* 确定性噪声：±10 µV */
    s_noise_seed = s_noise_seed * 1103515245u + 12345u;
    v += (int32_t)((s_noise_seed >> 16) & 0x1Fu) - 16;

    return v;
}

static void run_bpm(uint16_t bpm, bool filtered)
{
    uint32_t period = 30000u / (uint32_t)bpm;
    uint32_t i;
    ecg_sample_t s;
    uint16_t hr_x10 = 0u;
    uint16_t rr_ms = 0u;
    bool valid = false;
    int32_t expected = (int32_t)bpm * 10;
    int32_t diff;

    hr_detector_init();
    ecg_notch_init();
    s_noise_seed = 1u;
    s.flags = 0u;

    for (i = 0u; i < 6000u; ++i) {   /* 12 s */
        s.index = i;
        s.uv = synth_sample(i, period);
#if (BOARD_FEATURE_ECG_NOTCH != 0)
        if (filtered) {
            /* 与固件一致：先过 50 Hz 陷波，再送入心率检测。 */
            s.uv = ecg_notch_process(s.uv);
        }
#else
        (void)filtered;
#endif
        hr_detector_feed(&s);
    }

    valid = hr_detector_get(&hr_x10, &rr_ms, &valid);
    printf("hr_detector: %u BPM%s -> %u (0.1 BPM), rr=%u ms, valid=%d\n",
           (unsigned)bpm, filtered ? " (notch)" : "",
           (unsigned)hr_x10, (unsigned)rr_ms, (int)valid);

    TEST_ASSERT(valid);
    diff = (int32_t)hr_x10 - expected;
    TEST_ASSERT((diff <= 50) && (diff >= -50));
    TEST_ASSERT(rr_ms >= 250u);
    TEST_ASSERT(rr_ms <= 2000u);
    TEST_ASSERT((rr_ms + 20u) >= (uint16_t)(period * 2u));
    TEST_ASSERT((rr_ms <= (uint16_t)(period * 2u + 20u)));
}

static void test_timeout_and_suppression(void)
{
    ecg_sample_t s;
    uint16_t hr_x10 = 0u;
    uint16_t rr_ms = 0u;
    bool valid = false;
    uint32_t i;
    uint32_t period = 500u;   /* 60 BPM */

    hr_detector_init();
    s_noise_seed = 7u;
    s.flags = 0u;
    for (i = 0u; i < 4000u; ++i) {
        s.index = i;
        s.uv = synth_sample(i, period);
        hr_detector_feed(&s);
    }
    TEST_ASSERT(hr_detector_get(&hr_x10, &rr_ms, &valid));
    TEST_ASSERT(hr_x10 != ECG_HR_INVALID);

    /* 停搏 6 s：必须判无效并输出 0xFFFF，不允许沿用旧值 */
    for (i = 4000u; i < 7000u; ++i) {
        s.index = i;
        s.uv = 0;
        hr_detector_feed(&s);
    }
    valid = hr_detector_get(&hr_x10, &rr_ms, &valid);
    TEST_ASSERT(!valid);
    TEST_ASSERT_EQ_U16(ECG_HR_INVALID, hr_x10);
    TEST_ASSERT_EQ_U16(0u, rr_ms);

    /* 空指针参数安全 */
    TEST_ASSERT(!hr_detector_get(0, 0, 0));

    /* 导联脱落 / 饱和样本不参与检测 */
    hr_detector_init();
    s_noise_seed = 3u;
    s.flags = ECG_SAMPLE_FLAG_LEAD_OFF;
    for (i = 0u; i < 3000u; ++i) {
        s.index = i;
        s.uv = synth_sample(i, period);
        hr_detector_feed(&s);
    }
    TEST_ASSERT(!hr_detector_get(&hr_x10, &rr_ms, &valid));
    TEST_ASSERT_EQ_U16(ECG_HR_INVALID, hr_x10);

    hr_detector_init();
    s.flags = ECG_SAMPLE_FLAG_SATURATED;
    for (i = 0u; i < 3000u; ++i) {
        s.index = i;
        s.uv = synth_sample(i, period);
        hr_detector_feed(&s);
    }
    TEST_ASSERT(!hr_detector_get(&hr_x10, &rr_ms, &valid));
}

void test_hr_detector_run(void)
{
    run_bpm(60u, false);
    run_bpm(90u, false);
    run_bpm(120u, false);

#if (BOARD_FEATURE_ECG_NOTCH != 0)
    /* 验收要求：同一批 60/90/120 BPM 信号先过 50 Hz 陷波，再送入检测。 */
    run_bpm(60u, true);
    run_bpm(90u, true);
    run_bpm(120u, true);
#endif

    test_timeout_and_suppression();
}