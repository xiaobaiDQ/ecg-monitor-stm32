/**
 * @file    test_ecg_notch.c
 * @brief   50 Hz 陷波主机单测：阻带衰减、通带平坦度、直流不变、长跑不漂移。
 *
 * 测试信号为确定性整数正弦（四舍五入），只验证算法本身的频响与数值稳定性，
 * 不代替真机工频干扰（含相位抖动、谐波与削顶）的实测。
 */
#include "test_util.h"
#include "ecg_notch.h"
#include "board_config.h"
#include <math.h>

#if (BOARD_FEATURE_ECG_NOTCH != 0)

#define TEST_PI 3.14159265358979323846

/** 整数正弦：amplitude * sin(2*pi*f*n/fs)，四舍五入到整数 µV。 */
static int32_t sine_uv(int32_t amplitude, uint32_t freq_hz, uint32_t n)
{
    double phase = (2.0 * TEST_PI * (double)freq_hz * (double)n) /
                   (double)ECG_NOTCH_FS_HZ;
    double v = (double)amplitude * sin(phase);

    return (int32_t)((v >= 0.0) ? (v + 0.5) : (v - 0.5));
}

/** 输入/输出在同一窗口内的均方值之比（dB）。窗口需覆盖整数个周期。 */
static double measure_gain_db(int32_t amplitude, uint32_t freq_hz,
                              uint32_t skip, uint32_t count)
{
    uint32_t n;
    double in_energy = 0.0;
    double out_energy = 0.0;

    ecg_notch_init();
    for (n = 0u; n < (skip + count); ++n) {
        int32_t x = sine_uv(amplitude, freq_hz, n);
        int32_t y = ecg_notch_process(x);

        if (n >= skip) {
            in_energy += (double)x * (double)x;
            out_energy += (double)y * (double)y;
        }
    }

    if (in_energy <= 0.0) {
        return 0.0;
    }
    return 10.0 * log10(out_energy / in_energy);
}

static void test_stopband_and_passband(void)
{
    double db;

    /* 50 Hz：10 点/周期，跳过 500 点瞬态后测 2000 点（200 周期）。 */
    db = measure_gain_db(1000, 50u, 500u, 2000u);
    printf("ecg_notch: 50 Hz gain %.2f dB\n", db);
    TEST_ASSERT(db <= -20.0);

    /* 5 Hz：100 点/周期，测量 2000 点（20 周期）。 */
    db = measure_gain_db(1000, 5u, 500u, 2000u);
    printf("ecg_notch: 5 Hz gain %.2f dB\n", db);
    TEST_ASSERT((db >= -1.0) && (db <= 1.0));

    /* 40 Hz：12.5 点/周期，测量 4000 点（320 周期）。 */
    db = measure_gain_db(1000, 40u, 500u, 4000u);
    printf("ecg_notch: 40 Hz gain %.2f dB\n", db);
    TEST_ASSERT((db >= -1.0) && (db <= 1.0));
}

static void test_dc_unchanged(void)
{
    uint32_t n;
    int32_t y = 0;

    ecg_notch_init();
    for (n = 0u; n < 1000u; ++n) {
        y = ecg_notch_process(1000);
    }
    TEST_ASSERT_EQ_I32(1000, y);

    ecg_notch_init();
    for (n = 0u; n < 1000u; ++n) {
        y = ecg_notch_process(-1234);
    }
    TEST_ASSERT_EQ_I32(-1234, y);

    /* 0 输入保持 0，不产生偏置。 */
    ecg_notch_init();
    for (n = 0u; n < 1000u; ++n) {
        y = ecg_notch_process(0);
    }
    TEST_ASSERT_EQ_I32(0, y);
}

static void test_long_run_no_overflow_drift(void)
{
    uint32_t n;
    int32_t y = 0;
    int32_t max_abs = 0;

    ecg_notch_init();

    /* 10 万点通带信号（13 Hz，非整周期，覆盖各种相位），输出不得发散。 */
    for (n = 0u; n < 100000u; ++n) {
        y = ecg_notch_process(sine_uv(1000, 13u, n));
        if (y > max_abs) {
            max_abs = y;
        } else if (-y > max_abs) {
            max_abs = -y;
        }
    }
    printf("ecg_notch: 100k samples max |y| = %ld uV\n", (long)max_abs);
    TEST_ASSERT(max_abs <= 1200);

    /* 长跑后回到恒定输入：稳态输出必须精确回到该常量，证明没有累积漂移。 */
    for (n = 0u; n < 2000u; ++n) {
        y = ecg_notch_process(777);
    }
    TEST_ASSERT_EQ_I32(777, y);

    for (n = 0u; n < 2000u; ++n) {
        y = ecg_notch_process(0);
    }
    TEST_ASSERT_EQ_I32(0, y);
}

void test_ecg_notch_run(void)
{
    TEST_ASSERT_EQ_U32(500u, ECG_NOTCH_FS_HZ);
    TEST_ASSERT_EQ_U32(50u, ECG_NOTCH_FREQ_HZ);
    test_stopband_and_passband();
    test_dc_unchanged();
    test_long_run_no_overflow_drift();
}

#else

void test_ecg_notch_run(void)
{
    /* 编译开关关闭：陷波不在采样路径上，本组测试不注册任何断言，
       保证 run.ps1 的结果与加入滤波前逐项一致。 */
}

#endif /* BOARD_FEATURE_ECG_NOTCH */