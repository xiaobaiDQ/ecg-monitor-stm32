/**
 * @file    bsp_gpio.c
 * @brief   GPIO 桩实现。TODO(HW): 映射到 HAL_GPIO_Init / WritePin / ReadPin。
 */
#include "bsp_gpio.h"

bool bsp_gpio_config(board_gpio_port_t port, uint8_t pin, bsp_gpio_mode_t mode)
{
    (void)port;
    (void)pin;
    (void)mode;
    /* TODO(HW): 按 docs/hardware/README.md 的模式配置（推挽/上拉/复用开漏）。 */
    return false;
}

bool bsp_gpio_write(board_gpio_port_t port, uint8_t pin, bool level)
{
    (void)port;
    (void)pin;
    (void)level;
    /* TODO(HW): HAL_GPIO_WritePin。 */
    return false;
}

bool bsp_gpio_read(board_gpio_port_t port, uint8_t pin, bool *level)
{
    (void)port;
    (void)pin;
    (void)level;
    /* TODO(HW): HAL_GPIO_ReadPin；注意按键低有效、蜂鸣器经 NPN 反相。 */
    return false;
}