/**
 * @file    bsp_gpio.h
 * @brief   GPIO 抽象：端口用 board_config.h 的枚举，引脚 0~15。
 */
#ifndef BSP_GPIO_H
#define BSP_GPIO_H

#include <stdint.h>
#include <stdbool.h>
#include "board_config.h"

typedef enum {
    BSP_GPIO_MODE_IN_PULLUP = 0,
    BSP_GPIO_MODE_IN_FLOAT,
    BSP_GPIO_MODE_OUT_PP,
    BSP_GPIO_MODE_AF_PP,
    BSP_GPIO_MODE_AF_OD
} bsp_gpio_mode_t;

bool bsp_gpio_config(board_gpio_port_t port, uint8_t pin, bsp_gpio_mode_t mode);
bool bsp_gpio_write(board_gpio_port_t port, uint8_t pin, bool level);
bool bsp_gpio_read(board_gpio_port_t port, uint8_t pin, bool *level);

#endif /* BSP_GPIO_H */