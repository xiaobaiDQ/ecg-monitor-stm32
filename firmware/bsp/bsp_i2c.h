/**
 * @file    bsp_i2c.h
 * @brief   I2C1 抽象（OLED，400 kHz，7-bit 地址）。
 */
#ifndef BSP_I2C_H
#define BSP_I2C_H

#include <stdint.h>
#include <stdbool.h>

bool bsp_i2c_init(uint32_t clock_hz);

/** 向 7-bit 地址写 len 字节（阻塞，带超时）。 */
bool bsp_i2c_write(uint8_t addr7, const uint8_t *data, uint16_t len);

#endif /* BSP_I2C_H */