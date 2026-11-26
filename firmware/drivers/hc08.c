/**
 * @file    hc08.c
 * @brief   HC-08 驱动桩实现。
 */
#include "hc08.h"
#include "bsp_uart.h"

bool hc08_init(void)
{
    /* TODO(HW): 按实物手册确认出厂波特率后配置 USART2 115200 8N1。
       未确认波特率前不假装初始化成功。 */
    return false;
}

bool hc08_send(const uint8_t *data, uint16_t len)
{
    if ((data == 0) || (len == 0u)) {
        return false;
    }
    /* TODO(HW): 交给 USART2 DMA 发送环；缓冲不足时按 V2 6.5 丢最旧帧并计数。 */
    return bsp_uart_write(data, len);
}

bool hc08_is_connected(void)
{
    /* TODO(HW): 读 PB1 STATE 并转换为逻辑连接状态；有效电平待实物确认。
       未确认时一律返回 false，避免向用户谎报“已连接”。 */
    return false;
}