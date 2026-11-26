/**
 * @file    hr_detector.h
 * @brief   定点简化 Pan-Tompkins 心率检测（V2 第 6.2 节）。
 *
 * 纯 C99 / 零硬件依赖 / 零动态内存；输入 500 SPS µV 样本。
 * 处理链：基线去除（200 点）→ 5 点平滑 → 4 点微分 → 64 位平方 →
 * 75 点积分 → 自适应阈值 + 125 ms 不应期 → 5 点 RR 中位数。
 *
 * 边界说明：算法只用于日常观察与课程演示，不宣称医疗级准确率；
 * 参数需在实物数据上标定（V2 第 6.2 / 11 节）。
 */
#ifndef HR_DETECTOR_H
#define HR_DETECTOR_H

#include <stdint.h>
#include <stdbool.h>
#include "ecg_types.h"

/** 采样率固定 500 SPS（与 board_config 一致，核心模块不引用板级头文件）。 */
#define HR_DETECTOR_FS_HZ           500u
/** 连续 5 s 无有效 R 波即判心率无效。 */
#define HR_DETECTOR_TIMEOUT_SAMPLES (5u * HR_DETECTOR_FS_HZ)

/** 清空全部历史与结果（上电、导联恢复、环形缓冲溢出后调用）。 */
void hr_detector_init(void);

/**
 * @brief 送入一个样本。
 * @note 带 ECG_SAMPLE_FLAG_LEAD_OFF / SATURATED 的样本不参与峰值检测，
 *       但仍推进 5 s 无效超时计时。
 */
void hr_detector_feed(const ecg_sample_t *s);

/**
 * @brief 读取当前结果。
 * @param hr_x10 0.1 BPM；无效时为 ECG_HR_INVALID (0xFFFF)。
 * @param rr_ms  最近 5 个有效 RR 的中位数（ms）；无效时为 0。
 * @param valid  当前心率是否有效。
 * @return valid 的副本。
 */
bool hr_detector_get(uint16_t *hr_x10, uint16_t *rr_ms, bool *valid);

#endif /* HR_DETECTOR_H */