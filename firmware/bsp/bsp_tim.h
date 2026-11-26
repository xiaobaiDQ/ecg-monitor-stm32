/**
 * @file    bsp_tim.h
 * @brief   1 ms 时基（SysTick）与阻塞延时。
 *
 * 本模块的计数逻辑与硬件无关：SysTick_Handler（待接入 HAL）调用
 * bsp_tim_tick_isr()，主循环读取 bsp_tim_millis()。
 */
#ifndef BSP_TIM_H
#define BSP_TIM_H

#include <stdint.h>
#include <stdbool.h>

bool bsp_tim_init(void);

/** SysTick 中断调用；每 1 ms 一次。 */
void bsp_tim_tick_isr(void);

/** 上电后毫秒数（32 位自然回绕，比较用差值）。 */
uint32_t bsp_tim_millis(void);

void bsp_tim_delay_ms(uint32_t ms);

#endif /* BSP_TIM_H */