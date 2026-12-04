/**
 * @file    Buzzer.h
 * @brief   有源蜂鸣器（PB10，经 NPN 驱动，高电平鸣响）。
 */
#ifndef __BUZZER_H
#define __BUZZER_H

#include <stdint.h>

void Buzzer_Init(void);

/** 鸣响（高电平）。 */
void Buzzer_ON(void);

/** 关闭（低电平）。 */
void Buzzer_OFF(void);

/** 按布尔值设置开关，便于告警节奏直接驱动。 */
void Buzzer_Set(uint8_t on);

#endif