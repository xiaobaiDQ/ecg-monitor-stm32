/**
 * @file    ssd1306.h
 * @brief   SSD1306 128×64 OLED 驱动接口（I2C1，地址 0x3C）。
 *
 * 显存（1 KB）由 UI 层持有，驱动只负责初始化与整帧刷写；
 * 具体初始化序列待按实物屏模组手册核对（V2 第 4.3 节）。
 */
#ifndef SSD1306_H
#define SSD1306_H

#include <stdint.h>
#include <stdbool.h>

#define SSD1306_FRAME_BYTES (128u * 64u / 8u)

/** 初始化（关显示→时钟→复用率→电荷泵→寻址→开显示）。 */
bool ssd1306_init(void);

/** 整帧写入；fb 长度必须为 SSD1306_FRAME_BYTES。 */
bool ssd1306_flush(const uint8_t *fb);

/** 关闭显示（上电/异常时的安全状态）。 */
bool ssd1306_display_off(void);

#endif /* SSD1306_H */