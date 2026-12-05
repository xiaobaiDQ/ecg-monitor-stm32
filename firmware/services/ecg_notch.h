/**
 * @file    ecg_notch.h
 * @brief   50 Hz 工频陷波（二阶 IIR，定点 Q15，逐点处理）。
 *
 * 纯 C99 / 零硬件依赖 / 零动态内存：不包含任何 STM32 头文件，主机单测可直接编译。
 * 输入输出与 ecg_pipeline 相同，均为 µV 整数。
 *
 * 滤波器形式（直接 I 型）：
 *   y[n] = b0*x[n] + b1*x[n-1] + b2*x[n-2] - a1*y[n-1] - a2*y[n-2]
 *
 * 系数由 RBJ Audio EQ Cookbook 的 notch 公式生成（推导见 ecg_notch.c 与
 * tasks/T-014.md 第 5 节）：
 *   w0    = 2*pi*f0/fs
 *   alpha = sin(w0)/(2Q)
 *   b0 = b2 = 1/(1+alpha), b1 = -2cos(w0)/(1+alpha)
 *   a1 = b1,              a2 = (1-alpha)/(1+alpha)
 * 上述关系保证直流增益精确为 1（b0+b1+b2 == 1+a1+a2）。
 */
#ifndef ECG_NOTCH_H
#define ECG_NOTCH_H

#include <stdint.h>

/** 采样率，必须与 board_config.h 的 BOARD_ECG_SAMPLE_RATE_HZ 一致。 */
#define ECG_NOTCH_FS_HZ       500u
/** 陷波中心频率：工频 50 Hz。 */
#define ECG_NOTCH_FREQ_HZ     50u
/** 品质因数：带宽 = f0/Q = 8.33 Hz，40 Hz 处衰减约 0.5 dB。 */
#define ECG_NOTCH_Q           6u

/**
 * Q15 系数（1.0 = 32768），由上式按 fs=500、f0=50、Q=6 计算并四舍五入：
 *   alpha = sin(0.2*pi)/12   = 0.0489821
 *   b0 = b2 = 0.9533051      -> 31238
 *   b1 = a1 = -1.5424801     -> -50544
 *   a2 = 0.9066102           -> 29708
 * b0/b2 按 b0+b2 = 32768+a2 分配（b0 = (32768+a2)/2 向下取整，
 * b2 = 32768+a2-b0），使 b0+b1+b2 与 1+a1+a2 逐位相等，直流增益严格为 1。
 */
#define ECG_NOTCH_B0_Q15      31238
#define ECG_NOTCH_B1_Q15     (-50544)
#define ECG_NOTCH_B2_Q15      31238
#define ECG_NOTCH_A1_Q15     (-50544)
#define ECG_NOTCH_A2_Q15      29708

/** 复位滤波器状态（上电、重新开始采样时调用）。 */
void ecg_notch_init(void);

/**
 * @brief 处理一个采样点。
 * @param uv 输入 µV（与 ecg_pipeline 同一单位）。
 * @return 陷波后的 µV；直流分量与输入保持一致。
 * @note 非线程安全：只允许在同一个上下文（ADC 中断）中调用。
 */
int32_t ecg_notch_process(int32_t uv);

#endif /* ECG_NOTCH_H */