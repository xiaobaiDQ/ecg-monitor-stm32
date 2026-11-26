/**
 * @file    bsp_tim.c
 * @brief   1 ms 时基实现（计数与延时逻辑可直接主机测试）。
 */
#include "bsp_tim.h"
#include "board_config.h"

static volatile uint32_t s_millis;

bool bsp_tim_init(void)
{
    s_millis = 0u;
    /* TODO(HW): 配置 SysTick 1 ms 并使能中断。 */
    return false;
}

void bsp_tim_tick_isr(void)
{
    ++s_millis;
}

uint32_t bsp_tim_millis(void)
{
    return s_millis;
}

void bsp_tim_delay_ms(uint32_t ms)
{
    uint32_t start = s_millis;

    /* 32 位差值比较，天然可处理回绕。 */
    while ((uint32_t)(s_millis - start) < ms) {
        /* TODO(HW): 可换为 __WFI() 降低功耗。 */
    }
}

/* board_config.h 仅用于编译期核对时基与采样率关系（防止误改成非整数周期）。 */
#if (BOARD_ECG_SAMPLE_RATE_HZ % 2u) != 0u
#error "500 SPS 前提被破坏：BLE 2:1 抽点与 2 ms 采样节拍依赖偶数采样率"
#endif