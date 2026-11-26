/**
 * @file    bsp_i2c.c
 * @brief   I2C 桩实现。TODO(HW): 映射到 HAL_I2C_Init / Master_Transmit。
 */
#include "bsp_i2c.h"

bool bsp_i2c_init(uint32_t clock_hz)
{
    (void)clock_hz;
    /* TODO(HW): I2C1 400 kHz，PB6/PB7 复用开漏。 */
    return false;
}

bool bsp_i2c_write(uint8_t addr7, const uint8_t *data, uint16_t len)
{
    (void)addr7;
    (void)data;
    (void)len;
    /* TODO(HW): 阻塞写 + 超时；返回 HAL 状态而非假装成功。 */
    return false;
}