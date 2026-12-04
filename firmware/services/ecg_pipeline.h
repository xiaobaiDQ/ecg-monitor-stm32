/**
 * @file    ecg_pipeline.h
 * @brief   采样管道：24-bit 补码转 µV、单生产单消费环形缓冲、导联脱落去抖。
 *
 * 纯 C99 / 零硬件依赖 / 零动态内存。
 *
 * 并发约定（V2 第 8.5 节）：
 *  - 写指针（head）只在采样中断上下文更新；
 *  - 读指针（tail）只在主循环更新；
 *  - 中断永不覆盖未读样本：缓冲满时丢弃新样本并累加溢出计数。
 *
 * 两个入环入口共用同一环形缓冲、序号、溢出计数与脱落去抖：
 *  - ecg_pipeline_push_from_isr(raw[9])：保留原 ADS1292R 24 bit 帧入口，
 *    供既有测试与旧数据路径使用；
 *  - ecg_pipeline_push_uv_from_isr(uv, saturated)：AD8232 驱动把 ADC 码值
 *    换算为 µV 后直接入环。
 *
 * 导联脱落来源：驱动层每个样本读取 AD8232 的 LO-/LO+ 电平后调用
 * ecg_pipeline_note_lead_off() 注入原始电平。有效电平尚待实测，本模块只做
 * 50 ms 置位 / 500 ms 恢复的去抖，不解释极性。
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
 * @brief 中断内搬运一个已换算为 µV 的样本（AD8232 路径）。
 * @param uv        微伏值，已由驱动按 ADC 分辨率与模块增益换算。
 * @param saturated true 表示 ADC 码值接近 0 / 满量程，样本仍入环并带
 *                  ECG_SAMPLE_FLAG_SATURATED，但不参与心率峰值判定。
 * @return true 已入环；false 缓冲满（与 24 bit 入口共用溢出计数）。
 * @note 与 24 bit 入口共用同一缓冲、全局序号、溢出粘滞标志与脱落去抖。
 */
bool ecg_pipeline_push_uv_from_isr(int32_t uv, bool saturated);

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