/**
 * @file    LED.h
 * @brief   板载指示灯（PB11，高有效，1 kΩ 限流）。
 *
 * 旧底板工程的 LED1/LED2（PA1/PA2）与 ADS1292R DRDY、HC-08 TX 冲突，
 * 本任务已改为单灯 PB11。
 */
#ifndef __LED_H
#define __LED_H

#include <stdint.h>

void LED_Init(void);

/** 点亮（高电平）。 */
void LED_ON(void);

/** 熄灭（低电平）。 */
void LED_OFF(void);

/** 翻转当前输出电平。 */
void LED_Toggle(void);

#endif