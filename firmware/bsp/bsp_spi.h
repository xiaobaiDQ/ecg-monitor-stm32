/**
 * @file    bsp_spi.h
 * @brief   SPI 抽象：SPI1 为辅助/预留总线（当前 AD8232 走 ADC1，不使用 SPI1），SPI2 接 microSD（≤18 MHz，模式 0）。
 */
#ifndef BSP_SPI_H
#define BSP_SPI_H

#include <stdint.h>
#include <stdbool.h>

typedef enum {
    BSP_SPI_AUX = 0,   /* SPI1：辅助/预留，当前无外设占用 */
    BSP_SPI_SDCARD     /* SPI2 */
} bsp_spi_bus_t;

/**
 * @brief 初始化总线。
 * @param mode CPOL/CPHA 组合：0=模式0，1=模式1（microSD 用模式 0）。
 */
bool bsp_spi_init(bsp_spi_bus_t bus, uint32_t clock_hz, uint8_t mode);

/** 全双工传输 len 字节；rx 可为空（只发）。 */
bool bsp_spi_transfer(bsp_spi_bus_t bus, const uint8_t *tx, uint8_t *rx,
                      uint16_t len);

/** 仅发送若干 0xFF 时钟（SD 卡初始化用）。 */
bool bsp_spi_send_dummy(bsp_spi_bus_t bus, uint8_t value, uint16_t count);

#endif /* BSP_SPI_H */