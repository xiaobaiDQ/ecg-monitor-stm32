/**
 * @file    ad8232_scale.h
 * @brief   AD8232 ADC 码值转 µV 的纯 C 换算（无硬件依赖，供主机单测）。
 *
 * 换算公式（与驱动文档一致）：
 *   uv = (code - 输出中点) × VREF / (4096 × 模块增益)
 *
 * 当前宏取值下该比例恰好等于 825 / 1024，因此实现为“乘常数 + 算术移位”，
 * 避免在 500 SPS 中断里调用 64 位除法。宏改动后由编译期检查强制重新标定。
 */
#ifndef AD8232_SCALE_H
#define AD8232_SCALE_H

#include <stdint.h>

/** ADC 12 bit 码值（0~4095）转 µV（相对输出中点）。 */
int32_t ad8232_code_to_uv(uint16_t code);

#endif /* AD8232_SCALE_H */