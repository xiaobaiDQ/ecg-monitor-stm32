/**
 * @file    ssd1306.c
 * @brief   SSD1306 驱动桩实现。
 */
#include "ssd1306.h"
#include "bsp_i2c.h"
#include "board_config.h"

bool ssd1306_init(void)
{
    /* TODO(HW): 按屏模组手册发送初始化序列；写失败重试后上报显示错误。
       未接入 I2C 前返回 false。 */
    return false;
}

bool ssd1306_flush(const uint8_t *fb)
{
    if (fb == 0) {
        return false;
    }

    /* TODO(HW): 控制字节 0x40 + 1 KB 显存，分块写入并检查返回值。
       禁止在 SPI 采样中断期间执行（V2 第 8.1 节）。 */
    return false;
}

bool ssd1306_display_off(void)
{
    /* TODO(HW): 发送 0xAE（关显示）。 */
    return false;
}