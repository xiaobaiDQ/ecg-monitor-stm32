/**
 * @file    ecg_notch.c
 * @brief   50 Hz 工频陷波实现（Q15 定点，直接 I 型二阶 IIR）。
 *
 * 定点策略：Cortex-M3 无硬件浮点，全流程整数运算。系数 Q15；输出状态按
 * 2^15 放大保存（s = y * 2^15），反馈项先累加再右移，避免每个样本把输出
 * 截断到整数后形成 1 LSB 的直流偏置。这样恒定输入时稳态 s = x * 2^15，
 * 输出与输入逐位相等，不产生直流漂移。
 *
 * 系数推导（RBJ notch，fs=500 Hz、f0=50 Hz、Q=6）：
 *   w0    = 2*pi*50/500 = 0.2*pi
 *   alpha = sin(w0)/(2*Q) = 0.048982104
 *   1+alpha = 1.048982104
 *   b0 = b2 = 1/(1+alpha)            = 0.953305110
 *   b1 = -2*cos(w0)/(1+alpha)        = -1.542480069
 *   a1 = -2*cos(w0)/(1+alpha) = b1
 *   a2 = (1-alpha)/(1+alpha)         = 0.906610219
 * 换算 Q15 并微调 b0/b2 使 b0+b1+b2 == 32768+a1+a2（见 ecg_notch.h）。
 */
#include "ecg_notch.h"

/* 定点位数与四舍五入常数。 */
#define ECG_NOTCH_Q_BITS     15u
#define ECG_NOTCH_ROUND      (1ll << (ECG_NOTCH_Q_BITS - 1u))

/* 输入历史（µV 原值）与输出历史（µV × 2^15）。 */
static int32_t s_x1;
static int32_t s_x2;
static int64_t s_y1;
static int64_t s_y2;

/**
 * @brief  int64 值四舍五入右移 15 位（负数对称处理，不依赖实现定义行为）。
 */
static int64_t notch_round_q15(int64_t v)
{
    if (v >= 0)
    {
        return (v + ECG_NOTCH_ROUND) >> ECG_NOTCH_Q_BITS;
    }
    return -(((-v) + ECG_NOTCH_ROUND) >> ECG_NOTCH_Q_BITS);
}

void ecg_notch_init(void)
{
    s_x1 = 0;
    s_x2 = 0;
    s_y1 = 0;
    s_y2 = 0;
}

int32_t ecg_notch_process(int32_t uv)
{
    int64_t feedforward;
    int64_t feedback;
    int64_t y_scaled;

    /* b0..b2 与输入历史：Q15 系数 × µV，未缩放。 */
    feedforward = ((int64_t)ECG_NOTCH_B0_Q15 * (int64_t)uv)
                + ((int64_t)ECG_NOTCH_B1_Q15 * (int64_t)s_x1)
                + ((int64_t)ECG_NOTCH_B2_Q15 * (int64_t)s_x2);

    /* 反馈使用放大 2^15 的输出历史，累加后一次性右移，保留小数精度。 */
    feedback = notch_round_q15(
        ((int64_t)ECG_NOTCH_A1_Q15 * s_y1) +
        ((int64_t)ECG_NOTCH_A2_Q15 * s_y2));

    y_scaled = feedforward - feedback;

    s_x2 = s_x1;
    s_x1 = uv;
    s_y2 = s_y1;
    s_y1 = y_scaled;

    return (int32_t)notch_round_q15(y_scaled);
}