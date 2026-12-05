/**
 * @file    LED.h
 * @brief   板载指示灯（PC13，1 kΩ 限流）。
 *
 * 端口、引脚与有效电平原自 board_config.h 的 BOARD_LED_*；LED_ON 一律表示
 * “灯亮”，与引脚高低无关。旧底板工程的 LED1/LED2（PA1/PA2）与 ADS1292R
 * DRDY、HC-08 TX 冲突，本任务已改为单灯。
 */
#ifndef __LED_H
#define __LED_H

#include <stdint.h>

void LED_Init(void);

/** 点亮（按 BOARD_LED_ACTIVE_LOW 换算电平）。 */
void LED_ON(void);

/** 熄灭（按 BOARD_LED_ACTIVE_LOW 换算电平）。 */
void LED_OFF(void);

/** 翻转当前亮灭状态。 */
void LED_Toggle(void);

#endif