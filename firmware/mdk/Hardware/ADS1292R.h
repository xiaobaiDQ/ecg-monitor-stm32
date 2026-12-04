/**
 * @file    ADS1292R.h
 * @brief   ADS1292R 单导联心电前端驱动（SPI1 + DRDY/START/RESET GPIO）。
 *
 * 引脚（docs/hardware/README.md，board_config.h 集中定义）：
 *   CS=PA4  SCK=PA5  MISO=PA6  MOSI=PA7  DRDY=PA1(EXTI1 下降沿)
 *   RESET=PB0（低有效）  START=PA8（高有效）
 *   CLKSEL / PWDN 硬件直连 DVDD，不占用 GPIO。
 *
 * 重要：寄存器配置值尚未按 TI SBAS502 手册逐项复核（docs/hardware/README.md
 * 第 4 节「待实物确认清单」）。本驱动因此不写任何“看起来已配置”的臆造位值：
 * 所有配置寄存器写入值统一为 0x00 并标注 TODO，待手册复核后替换。
 */
#ifndef ADS1292R_H
#define ADS1292R_H

#include <stdint.h>

/** 采样帧：状态 3 B + CH1 24-bit 3 B + CH2 24-bit 3 B。 */
#define ADS1292R_DATA_FRAME_BYTES   9u

typedef enum {
    ADS1292R_OK = 0,
    ADS1292R_ERR_ARG,
    ADS1292R_ERR_SPI,
    ADS1292R_ERR_TIMEOUT
} ads1292r_status_t;

/**
 * @brief  复位并初始化前端（SPI1 模式 1，2.25 MHz）。
 * @note   顺序：上电 ≥10 ms → RESET 低 → 高 → SDATAC → 写配置寄存器
 *         （值待手册复核）→ RDATAC → START 拉高。
 * @retval ADS1292R_OK 初始化流程完成（未做 ID 比对，ID 期望值待手册确认）。
 */
ads1292r_status_t ADS1292R_Init(void);

/** 读单个寄存器（RREG）。 */
ads1292r_status_t ADS1292R_ReadReg(uint8_t reg, uint8_t *value);

/** 写单个寄存器（WREG）。 */
ads1292r_status_t ADS1292R_WriteReg(uint8_t reg, uint8_t value);

/**
 * @brief  读取一帧 9 字节数据（RDATAC 模式下由 DRDY 触发）。
 * @param  raw 输出缓冲，至少 ADS1292R_DATA_FRAME_BYTES 字节；
 *             raw[3..5] 为 CH1 24-bit 补码（小端），供 ecg_pipeline 使用。
 * @retval ADS1292R_OK 成功；失败时不保证 raw 内容有效。
 */
ads1292r_status_t ADS1292R_ReadData(uint8_t raw[ADS1292R_DATA_FRAME_BYTES]);

/** START 引脚置高（开始转换）。 */
void ADS1292R_Start(void);

/** START 引脚置低（停止转换）。 */
void ADS1292R_Stop(void);

/** 读取 ID 寄存器；失败返回 0xFF（期望值待手册复核，勿据此判定型号）。 */
uint8_t ADS1292R_ReadId(void);

/**
 * @brief  DRDY 下降沿中断入口，由 EXTI1_IRQHandler 调用（只置标志）。
 */
void ADS1292R_IsrDrdy(void);

/** 读取并清除 DRDY 挂起标志（主循环调用，返回 1 表示有新数据）。 */
uint8_t ADS1292R_TakeDrdy(void);

#endif /* ADS1292R_H */