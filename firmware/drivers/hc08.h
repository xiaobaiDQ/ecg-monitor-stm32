/**
 * @file    hc08.h
 * @brief   HC-08 BLE 串口透传模块接口（USART2，115200 8N1）。
 *
 * 出厂波特率、AT 指令集、GATT UUID 与 STATE 引脚有效电平均待实物确认
 * （docs/hardware/README.md 第 4 节），未确认前不得宣称已连接。
 */
#ifndef HC08_H
#define HC08_H

#include <stdint.h>
#include <stdbool.h>

bool hc08_init(void);

/** 发送一帧字节流。 */
bool hc08_send(const uint8_t *data, uint16_t len);

/**
 * @brief 读取模块连接状态。
 * @return false 表示 STATE 引脚未引出或有效电平未确认，不能判定为已连接。
 */
bool hc08_is_connected(void);

#endif /* HC08_H */