/**
 * @file    ecg_waveform.h
 * @brief   心电波形列换算：500 SPS 抽点为 125 Hz，一屏 125 列 = 1 秒。
 *
 * 纯 C99 / 零硬件依赖 / 零动态内存：只把 ecg_sample_t（µV + flags）换算成
 * 屏幕每一列的纵向像素位置，不调用 OLED、GPIO 或任何寄存器函数，便于主机单测。
 *
 * 约定：
 *  - 每 4 个输入样本取 1 个（500 SPS → 125 Hz），只在第 4 个样本到达时产生一列；
 *  - 共 125 列；新列从最右（列 124）进入，旧列整体左移，最旧一列移出；
 *  - 饱和或导联脱落期间的样本对应列返回 -1（留空），不参与连线；
 *  - 纵向：0 为屏幕顶部、HEIGHT-1 为底部，零点在 ZERO_Y，超出满量程贴边。
 */
#ifndef ECG_WAVEFORM_H
#define ECG_WAVEFORM_H

#include <stdint.h>
#include <stdbool.h>
#include "ecg_types.h"

/** 一屏列数：125 Hz × 1 s。 */
#define ECG_WAVEFORM_COLUMNS        125u
/** 抽点比例：500 SPS 每 4 个样本取 1 个 → 125 Hz。 */
#define ECG_WAVEFORM_DECIMATION     4u
/** 波形区高度（像素）：OLED 上方 48 行为波形，下 16 行为文字。 */
#define ECG_WAVEFORM_HEIGHT         48u
/** 零点所在行（48 像素高度的中线）。 */
#define ECG_WAVEFORM_ZERO_Y         24u

/* TODO(HW): 纵向满量程（µV）待标定。
 * 1000 µV = 1 mV 是常见心电幅度占位值；真机按实际波形幅度与 AD8232
 * 增益标定后再调整，不得当成已确认的器件量程。 */
#define ECG_WAVEFORM_FULL_SCALE_UV  1000l

/** 复位为全空（所有列无效）。 */
void ecg_waveform_init(void);

/**
 * @brief  送入一个采样；每满 4 个样本才更新一列。
 * @param  sample 采样值（µV + flags），可为 NULL（忽略）。
 * @note   饱和或脱落样本同样占一列但标记为空，恢复后自动继续画。
 */
void ecg_waveform_push_sample(const ecg_sample_t *sample);

/**
 * @brief  读取某一列对应的纵向像素位置。
 * @param  column 0~124，0 为最旧、124 为最新
 * @return 0~47 为有效行；-1 表示该列留空（无效样本、尚未填满或列号越界）。
 */
int16_t ecg_waveform_column(uint8_t column);

#endif /* ECG_WAVEFORM_H */