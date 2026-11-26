/**
 * @file    ecg_pipeline.h
 * @brief   采样管道：24-bit 补码转 µV、单生产单消费环形缓冲、导联脱落去抖。
 *
 * 纯 C99 / 零硬件依赖 / 零动态内存。
 *
 * 并发约定（V2 第 8.5 节）：
 *  - 写指针（head）只在 DRDY 中断上下文更新；
 *  - 读指针（tail）只在主循环更新；
 *  - 中断永不覆盖未读样本：缓冲满时丢弃新样本并累加溢出计数。
 *
 * 导联脱落来源：ADS1292R 的 LOFF_STAT 寄存器位定义仍待按 TI SBAS502 复核
 * （docs/hardware/README.md「待实物确认清单」），因此本模块不解析 9 字节帧
 * 状态字中的未核实位；由驱动层读到 LOFF_STAT 后调用
 * ecg_pipeline_note_lead_off() 注入原始电平，管道内按 500 SPS 做
 * 50 ms 置位 / 500 ms 恢复的去抖，杜绝臆造寄存器位。
 */
#ifndef ECG_PIPELINE_H
#define ECG_PIPELINE_H

#include <stdint.h>
#include <stdbool.h>
#include "ecg_types.h"

/** 环形缓冲容量（样本），V2 第 8.5 节。 */
#define ECG_PIPELINE_CAPACITY       512u
/** 24-bit 满量程附近判定饱和的码值门限（V2 第 6.1 节，约 8388600）。 */
#define ECG_PIPELINE_SATURATION_CODE 8388600l
/** 脱落确认 50 ms；恢复确认 500 ms（500 SPS 下折算为样本数）。 */
#define ECG_PIPELINE_LEAD_OFF_CONFIRM_SAMPLES   25u
#define ECG_PIPELINE_LEAD_OFF_RECOVER_SAMPLES   250u

/** 复位缓冲与统计；上电初始化及溢出后由主循环调用。 */
void ecg_pipeline_init(void);

/**
 * @brief 中断内搬运一个 9 字节采样帧（状态 + CH1 + CH2）。
 * @param raw 9 字节，raw[3..5] 为通道 1 的 24-bit 补码小端。
 * @return true 已入环；false 缓冲满（新样本被丢弃，溢出计数 +1）。
 * @note 只做搬运与换算；饱和由码值幅度判定，不读未核实的状态位。
 */
bool ecg_pipeline_push_from_isr(const uint8_t raw[9]);

/**
 * @brief 更新原始导联脱落电平（由驱动层读 LOFF_STAT 后注入）。
 * @note 该值参与逐样本去抖，可在中断上下文调用。
 */
void ecg_pipeline_note_lead_off(bool raw_off);

/** 取出一个样本；空缓冲返回 false。 */
bool ecg_pipeline_pop(ecg_sample_t *out);

/** 累计丢弃的新样本数（缓冲满）。 */
uint32_t ecg_pipeline_overflow_count(void);

/** 读取并清除“曾发生溢出”粘滞标志（主循环据此重置心率算法）。 */
bool ecg_pipeline_take_overflow_flag(void);

/** 去抖后的导联脱落状态。 */
bool ecg_pipeline_lead_off(void);

/** 已接收样本总数（含被丢弃者），用作下一全局序号。 */
uint32_t ecg_pipeline_total_samples(void);

/** 当前缓冲内可读样本数。 */
uint16_t ecg_pipeline_count(void);

/** 24-bit 补码（小端 b[0..2]）转 µV：code * 481 / 10000。 */
int32_t raw24_to_uv(const uint8_t b[3]);

/** 24-bit 补码（小端 b[0..2]）转有符号码值，供饱和判定与测试使用。 */
int32_t raw24_to_code(const uint8_t b[3]);

#endif /* ECG_PIPELINE_H */