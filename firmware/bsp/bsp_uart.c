/**
 * @file    bsp_uart.c
 * @brief   USART2 桩实现。TODO(HW): 映射到 HAL_UART_Init + DMA 发送环。
 */
#include "bsp_uart.h"

bool bsp_uart_init(uint32_t baud)
{
    (void)baud;
    /* TODO(HW): USART2 115200 8N1，PA2 复用推挽 TX / PA3 上拉输入 RX。 */
    return false;
}

bool bsp_uart_write(const uint8_t *data, uint16_t len)
{
    (void)data;
    (void)len;
    /* TODO(HW): DMA 发送 + 512 B 环形缓冲；不得在阻塞发送中长时间占用主循环。 */
    return false;
}

uint16_t bsp_uart_tx_free(void)
{
    /* TODO(HW): 返回 DMA 发送环剩余空间。 */
    return 0u;
}