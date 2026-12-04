/**
 * @file    ecg_waveform.c
 * @brief   波形列换算实现（纯 C，无硬件依赖）。
 */
#include "ecg_waveform.h"

#define ECG_WAVEFORM_INVALID_COLUMN (-1)

/* 每列纵向位置：-1 表示该列留空。125 B 静态 RAM。 */
static int16_t s_columns[ECG_WAVEFORM_COLUMNS];
/* 500 SPS → 125 Hz 的抽点计数。 */
static uint8_t s_decim_count;

void ecg_waveform_init(void)
{
    uint16_t i;

    for (i = 0u; i < (uint16_t)ECG_WAVEFORM_COLUMNS; ++i) {
        s_columns[i] = ECG_WAVEFORM_INVALID_COLUMN;
    }
    s_decim_count = 0u;
}

/**
 * @brief  µV → 纵向行号：零点在 ZERO_Y，正电压向上，超出满量程贴边。
 */
static int16_t ecg_waveform_uv_to_y(int32_t uv)
{
    int32_t offset;
    int32_t y;

    if (uv > (int32_t)ECG_WAVEFORM_FULL_SCALE_UV) {
        uv = (int32_t)ECG_WAVEFORM_FULL_SCALE_UV;
    } else if (uv < -(int32_t)ECG_WAVEFORM_FULL_SCALE_UV) {
        uv = -(int32_t)ECG_WAVEFORM_FULL_SCALE_UV;
    }

    /* 半屏像素 = HEIGHT/2 = 24；先限幅再相乘，避免大 µV 溢出。 */
    offset = (int32_t)((uv * (int32_t)(ECG_WAVEFORM_HEIGHT / 2u)) /
                       (int32_t)ECG_WAVEFORM_FULL_SCALE_UV);
    y = (int32_t)ECG_WAVEFORM_ZERO_Y - offset;

    if (y < 0) {
        y = 0;
    } else if (y > (int32_t)(ECG_WAVEFORM_HEIGHT - 1u)) {
        y = (int32_t)(ECG_WAVEFORM_HEIGHT - 1u);
    }
    return (int16_t)y;
}

void ecg_waveform_push_sample(const ecg_sample_t *sample)
{
    int16_t y;
    uint16_t i;

    if (sample == 0) {
        return;
    }

    ++s_decim_count;
    if (s_decim_count < (uint8_t)ECG_WAVEFORM_DECIMATION) {
        return;
    }
    s_decim_count = 0u;

    if ((sample->flags & (ECG_SAMPLE_FLAG_LEAD_OFF | ECG_SAMPLE_FLAG_SATURATED)) != 0u) {
        y = ECG_WAVEFORM_INVALID_COLUMN;
    } else {
        y = ecg_waveform_uv_to_y(sample->uv);
    }

    /* 新数据从右侧进入：整体左移一列，最旧一列被移出。 */
    for (i = 0u; (uint16_t)(i + 1u) < (uint16_t)ECG_WAVEFORM_COLUMNS; ++i) {
        s_columns[i] = s_columns[i + 1u];
    }
    s_columns[ECG_WAVEFORM_COLUMNS - 1u] = y;
}

int16_t ecg_waveform_column(uint8_t column)
{
    if (column >= (uint8_t)ECG_WAVEFORM_COLUMNS) {
        return ECG_WAVEFORM_INVALID_COLUMN;
    }
    return s_columns[column];
}