/**
 * @file    Key.h
 * @brief   3 键扫描（KEY1=PB5 / KEY2=PB8 / KEY3=PB9，低有效上拉）。
 *
 * 非阻塞：Key_Scan 由主循环约每 10 ms 调用一次，内部做 2 次采样确认消抖，
 * 只在“按下沿”返回一次键码，不等待松手，避免阻塞心电采样。
 */
#ifndef __KEY_H
#define __KEY_H

#include <stdint.h>

void Key_Init(void);

/**
 * @brief  扫描按键。
 * @retval 0 无新按键；1=KEY1，2=KEY2，3=KEY3
 */
uint8_t Key_Scan(void);

/** 兼容底板工程旧接口，等价于 Key_Scan。 */
uint8_t Key_GetNum(void);

#endif