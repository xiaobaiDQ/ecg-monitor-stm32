#ifndef __OLED_H
#define __OLED_H

#include <stdint.h>

/** 显存按页存放：8 页 × 128 列 = 1024 B（128×64 单色，bit=1 点亮）。 */
#define OLED_GRAM_PAGES     8u
#define OLED_GRAM_WIDTH     128u
#define OLED_GRAM_HEIGHT    64u

void OLED_Init(void);
void OLED_Clear(void);
void OLED_ShowChar(uint8_t Line, uint8_t Column, char Char);
void OLED_ShowString(uint8_t Line, uint8_t Column, char *String);
void OLED_ShowNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length);
void OLED_ShowSignedNum(uint8_t Line, uint8_t Column, int32_t Number, uint8_t Length);
void OLED_ShowHexNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length);
void OLED_ShowBinNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length);

/* 像素绘图接口：先写 1 KB 静态显存，再由 BufferFlush* 一次性写屏。
 * 原有文本接口仍直接写屏，行为与调用方式不变。 */

/** 清空显存（不影响屏幕，直到调用 BufferFlush*）。 */
void OLED_BufferClear(void);

/** 在显存上画点；坐标越界忽略，color=0 熄灭、非 0 点亮。 */
void OLED_DrawPixel(uint8_t x, uint8_t y, uint8_t color);

/** 在显存上画线（Bresenham，包含两端点）；坐标越界部分自动裁剪。 */
void OLED_DrawLine(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1, uint8_t color);

/**
 * @brief  把整块显存（8 页 × 128 列）写到屏幕。
 * @retval 1 成功；0 失败（I2C 超时，本次刷新已放弃，不会无限等待）。
 */
uint8_t OLED_BufferFlush(void);

/**
 * @brief  把显存中连续若干页写到屏幕。
 * @param  first_page 起始页 0~7
 * @param  page_count 页数 1~8，且 first_page + page_count ≤ 8
 * @retval 1 成功；0 参数错误或 I2C 超时。
 */
uint8_t OLED_BufferFlushPages(uint8_t first_page, uint8_t page_count);

#endif