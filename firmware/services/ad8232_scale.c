/**
 * @file    ad8232_scale.c
 * @brief   AD8232 码值转 µV：常数乘法 + 移位，结果与原 64 位除法一致。
 */
#include "ad8232_scale.h"
#include "board_config.h"

/* 3300000 / (4096 × 1000) = 825 / 1024，精确约分。 */
#define AD8232_UV_SCALE_NUM     825l
#define AD8232_UV_SCALE_SHIFT   10u

/* 待标定宏（VREF / 增益 / 满量程码数）一旦改动，825/1024 不再等价，
 * 这里直接编译失败，避免悄悄给出错误 µV。 */
#if ((BOARD_AD8232_ADC_VREF_UV * 1024ul) != \
     (BOARD_AD8232_ADC_FULL_SCALE_CODES * BOARD_AD8232_MODULE_GAIN * 825ul))
#error "AD8232 scaling changed: recalibrate AD8232_UV_SCALE_NUM/SHIFT in ad8232_scale.c"
#endif

int32_t ad8232_code_to_uv(uint16_t code)
{
    int32_t delta;
    int32_t scaled;

    delta = (int32_t)code - (int32_t)BOARD_AD8232_OUTPUT_MIDPOINT_CODE;
    scaled = delta * AD8232_UV_SCALE_NUM;

    /* C 的整数除法向 0 截断；算术右移对负数是向下取整，故负数先取绝对值。 */
    if (scaled >= 0) {
        return (int32_t)(scaled >> AD8232_UV_SCALE_SHIFT);
    }
    return (int32_t)-(int32_t)((-scaled) >> AD8232_UV_SCALE_SHIFT);
}