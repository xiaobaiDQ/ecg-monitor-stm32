/**
 * @file    bsp_spi.c
 * @brief   SPI 桩实现。TODO(HW): 映射到 HAL_SPI_Init / TransmitReceive。
 */
#include "bsp_spi.h"

bool bsp_spi_init(bsp_spi_bus_t bus, uint32_t clock_hz, uint8_t mode)
{
    (void)bus;
    (void)clock_hz;
    (void)mode;
    /* TODO(HW): SPI1 分频 32 -> 2.25 MHz 模式 1；SPI2 初始化 400 kHz、运行 ≤18 MHz 模式 0。
       具体分频须按实际 SYSCLK 计算并核对不超过 ADS1292R 的 4 MHz 上限。 */
    return false;
}

bool bsp_spi_transfer(bsp_spi_bus_t bus, const uint8_t *tx, uint8_t *rx,
                      uint16_t len)
{
    (void)bus;
    (void)tx;
    (void)rx;
    (void)len;
    /* TODO(HW): 阻塞式全双工传输，带超时；DRDY 中断内只读 9 字节。 */
    return false;
}

bool bsp_spi_send_dummy(bsp_spi_bus_t bus, uint8_t value, uint16_t count)
{
    (void)bus;
    (void)value;
    (void)count;
    /* TODO(HW): SD 卡上电至少 74 个时钟。 */
    return false;
}