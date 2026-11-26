/**
 * @file    bsp_clock.h
 * @brief   时钟与系统时基（72 MHz，HSE 8 MHz × PLL9）。
 *
 * 桩实现：真实 HAL RCC 配置在 Keil 工程接入 STM32CubeMX 生成代码后补全。
 */
#ifndef BSP_CLOCK_H
#define BSP_CLOCK_H

#include <stdint.h>
#include <stdbool.h>

/** 初始化 72 MHz 系统时钟；未接入 HAL 前返回 false。 */
bool bsp_clock_init(void);

/** 当前 SYSCLK（Hz）；初始化失败返回 0。 */
uint32_t bsp_clock_get_hz(void);

#endif /* BSP_CLOCK_H */