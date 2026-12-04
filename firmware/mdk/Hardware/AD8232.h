/**
 * @file    AD8232.h
 * @brief   AD8232 单导联心电前端驱动（TIM3 定时触发 ADC1 通道 0）。
 *
 * 引脚（docs/hardware/README.md 第 2 节，board_config.h 集中定义）：
 *   OUTPUT = PA0（ADC1_IN0）  LO- = PA1  LO+ = PB0  SDN 不接。
 *
 * 采样链路：
 *   TIM3 更新事件（TRGO，500 Hz）→ ADC1 外部触发单次转换
 *   → ADC1_2_IRQHandler → AD8232_IsrSample() 读取 DR 并写入 ecg_pipeline。
 * 选择“定时器触发单次转换 + EOC 中断搬运”而不是 DMA 循环：500 SPS 下
 * 单次中断只需数微秒，省去 DMA 半满/全满缓冲与所有权管理；转换节拍完全由
 * 硬件定时器决定，不依赖主循环轮询。
 *
 * 未实测项（见 board_config.h）：模块增益、输出中点、LO-/LO+ 有效电平。
 * 本驱动不把这些值写成“已确认”，换实物后只需改宏并复测。
 */
#ifndef AD8232_H
#define AD8232_H

#include <stdint.h>

/** 驱动状态码。初始化失败时主循环应停止采集并保留界面提示。 */
typedef enum {
    AD8232_OK = 0,
    AD8232_ERR_ADC_CAL
} ad8232_status_t;

/**
 * @brief  初始化 PA0 模拟输入、LO-/LO+ 输入、ADC1 校准与 TIM3 500 Hz 触发。
 * @retval AD8232_OK 采样已启动；AD8232_ERR_ADC_CAL ADC 校准超时（采样未启动）。
 */
ad8232_status_t AD8232_Init(void);

/** 停止定时器、外部触发与 ADC（初始化失败或需要停采时调用）。 */
void AD8232_Stop(void);

/**
 * @brief  ADC1 转换完成中断入口，由 ADC1_2_IRQHandler 调用。
 * @note   只做：读 DR → 码值转 µV → 读 LO-/LO+ → 送入 ecg_pipeline。
 *         心率、显示、串口、SD 均不得在此执行。
 */
void AD8232_IsrSample(void);

/** ADC 码值转 µV（相对输出中点，系数 = VREF / 4096 / 模块增益）。 */
int32_t AD8232_CodeToUv(uint16_t code);

/** 码值是否接近 0 或满量程（饱和保护，不进入心率计算）。 */
uint8_t AD8232_IsSaturated(uint16_t code);

#endif /* AD8232_H */