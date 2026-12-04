/**
 * @file    HC08.h
 * @brief   HC-08 BLE 4.0 串口透传模块驱动（USART2，115200 8N1）。
 *
 * 引脚：TX=PA2（MCU 发送）、RX=PA3（MCU 接收）、STATE=PB1（输入，
 * 高/低有效待实物确认，docs/hardware/README.md 第 4 节）。
 * 当前为轮询发送；DMA 收发留到后续里程碑（TODO）。
 */
#ifndef HC08_H
#define HC08_H

#include <stdint.h>

/** 初始化 USART2 与 STATE 引脚。 */
void HC08_Init(void);

/**
 * @brief  轮询发送一段字节。
 * @param  data 缓冲；len 为 0 或 data 为空时直接返回 false。
 * @param  len  字节数。
 * @retval 1 全部发出；0 参数错误或等待 TXE 超时。
 */
uint8_t HC08_Send(const uint8_t *data, uint16_t len);

/** 发送以 '\0' 结尾的字符串。 */
uint8_t HC08_SendString(const char *text);

/**
 * @brief  读取 STATE 引脚原始电平。
 * @retval 0 或 1；有效电平（已连接为高还是低）待实物确认，调用方不得据此
 *         断言“已连接”，只能作为原始观测值输出。
 */
uint8_t HC08_PollState(void);

#endif /* HC08_H */