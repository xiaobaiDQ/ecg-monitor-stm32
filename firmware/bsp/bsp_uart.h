/**
 * @file    bsp_uart.h
 * @brief   USART2 抽象（HC-08，115200 8N1，仅发送）。
 */
#ifndef BSP_UART_H
#define BSP_UART_H

#include <stdint.h>
#include <stdbool.h>

bool bsp_uart_init(uint32_t baud);

/** 阻塞发送；真实实现应改为 DMA + 发送环（V2 第 6.5 节）。 */
bool bsp_uart_write(const uint8_t *data, uint16_t len);

/** 发送环剩余空间（字节）；无 DMA 实现返回 0 表示不可用。 */
uint16_t bsp_uart_tx_free(void);

#endif /* BSP_UART_H */