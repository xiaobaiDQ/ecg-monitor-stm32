/**
 * @file    bsp_clock.c
 * @brief   时钟桩实现。TODO(HW): 用 STM32CubeMX 生成 RCC 配置后替换。
 */
#include "bsp_clock.h"

bool bsp_clock_init(void)
{
    /* TODO(HW): HSE 8 MHz -> PLL x9 -> SYSCLK 72 MHz；APB2 72 MHz / APB1 36 MHz。
       未接入 HAL 前不得假装时钟已配置成功。 */
    return false;
}

uint32_t bsp_clock_get_hz(void)
{
    /* TODO(HW): 返回 HAL_RCC_GetSysClockFreq() 的实际值。 */
    return 0u;
}