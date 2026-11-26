/**
 * @file    ads1292r.c
 * @brief   ADS1292R 驱动桩实现（未写任何未核实的寄存器位值）。
 */
#include "ads1292r.h"
#include "bsp_gpio.h"
#include "bsp_spi.h"
#include "board_config.h"

ads1292r_status_t ads1292r_init(void)
{
    /* TODO(HW): 依次完成：
       1) 3V3 稳定后延时 ≥10 ms；
       2) RESET 低 → 高，延时 ≥1 ms；
       3) SPI 命令 SDATAC；
       4) 写 CONFIG/CH/RLD/LOFF 寄存器（位值待 TI SBAS502 复核）；
       5) RDATAC + START；
       6) 读 ID 与手册比对，不匹配返回 ADS1292R_ERR_ID。
       当前桩实现不触碰硬件，直接返回错误。 */
    return ADS1292R_ERR_SPI;
}

ads1292r_status_t ads1292r_read_data(uint8_t raw[ADS1292R_DATA_FRAME_BYTES])
{
    if (raw == 0) {
        return ADS1292R_ERR_ARG;
    }

    /* TODO(HW): CS 拉低 → SPI 读 9 字节 → CS 拉高；读取须在下一个 DRDY 前完成。
       当前不输出任何伪数据。 */
    return ADS1292R_ERR_SPI;
}

void ads1292r_set_start(bool on)
{
    (void)on;
    /* TODO(HW): bsp_gpio_write(BOARD_ADS1292R_START_*, on)。 */
}

ads1292r_status_t ads1292r_read_lead_off(bool *positive, bool *negative)
{
    if ((positive == 0) || (negative == 0)) {
        return ADS1292R_ERR_ARG;
    }

    /* TODO(HW): 读 LOFF_STAT 正/负端脱落位（位定义待手册复核）。 */
    return ADS1292R_ERR_SPI;
}