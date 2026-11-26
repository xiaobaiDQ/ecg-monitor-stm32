/**
 * @file    ads1292r.h
 * @brief   ADS1292R 驱动接口（SPI1 + DRDY/START/RESET GPIO）。
 *
 * 重要：寄存器地址、位定义、导联脱落电流档位与 ID 值均待按 TI SBAS502
 * 数据手册逐项复核（docs/hardware/README.md 第 4 节）。本文件刻意不写任何
 * 未经核实的十六进制寄存器值；桩实现返回错误，避免“看起来已配置”。
 */
#ifndef ADS1292R_H
#define ADS1292R_H

#include <stdint.h>
#include <stdbool.h>

#define ADS1292R_DATA_FRAME_BYTES 9u   /* 状态 1 B + CH1 3 B + CH2 3 B（V2 第 4.2 节） */

typedef enum {
    ADS1292R_OK = 0,
    ADS1292R_ERR_ARG,
    ADS1292R_ERR_SPI,
    ADS1292R_ERR_ID,        /* ID 与手册不符：进入 AFE ERR，停止采集 */
    ADS1292R_ERR_TIMEOUT
} ads1292r_status_t;

/**
 * @brief 复位并配置前端。
 * @note 顺序（V2 第 4.2 节）：上电 ≥10 ms → RESET 低 ≥1 µs 后拉高 →
 *       等待 ≥1 ms → SDATAC → 写寄存器 → RDATAC → START。
 *       TODO(HW): 寄存器值待手册复核后填入。
 */
ads1292r_status_t ads1292r_init(void);

/** DRDY 下降沿后读取 9 字节；失败返回错误且不输出半帧数据。 */
ads1292r_status_t ads1292r_read_data(uint8_t raw[ADS1292R_DATA_FRAME_BYTES]);

/** START 引脚控制（高有效）。 */
void ads1292r_set_start(bool on);

/**
 * @brief 读取 LOFF_STAT 正/负端导联脱落状态。
 * @note TODO(HW): 位定义待手册复核；返回 ADS1292R_ERR_SPI 表示尚未实现。
 */
ads1292r_status_t ads1292r_read_lead_off(bool *positive, bool *negative);

#endif /* ADS1292R_H */