/**
 * @file    ble_link.h
 * @brief   BLE 上行帧组帧：2:1 抽点、波形帧 0x11、状态帧 0x12、CRC-16/MODBUS。
 *
 * 纯 C99 / 零硬件依赖 / 零动态内存；字节流经 USART2 交给 HC-08。
 * 帧格式见工程方案 V2 第 7.1 节：SOF(AA 55) + ver_type + seq + count +
 * start_index(u32 LE) + hr_x10(u16 LE) + flags + count×int24 LE + crc16(u16 LE)。
 */
#ifndef BLE_LINK_H
#define BLE_LINK_H

#include <stdint.h>
#include <stdbool.h>
#include "ecg_types.h"

#define BLE_LINK_SOF0               0xAAu
#define BLE_LINK_SOF1               0x55u
#define BLE_LINK_TYPE_WAVE          0x11u   /* 版本 1，类型 1 */
#define BLE_LINK_TYPE_STATUS        0x12u
#define BLE_LINK_FRAME_SAMPLES      20u     /* 每帧波形样本数（80 ms @250 SPS） */
#define BLE_LINK_MAX_SAMPLES        20u
#define BLE_LINK_WAVE_FRAME_BYTES   (14u + 3u * BLE_LINK_MAX_SAMPLES)  /* 74 B */
#define BLE_LINK_STATUS_FRAME_BYTES 14u
#define BLE_LINK_MAX_FRAME_BYTES    BLE_LINK_WAVE_FRAME_BYTES

/** 复位抽点状态、序号与待发帧。 */
void ble_link_init(void);

/**
 * @brief 送入一个原始样本，按 sample.index 偶数抽取 250 SPS。
 * @param hr_x10 组帧时使用的心率（0.1 BPM）。
 * @param flags  ECG_FLAG_*（同一帧内按位或累积）。
 * @return true 表示本次调用凑满 20 样本并生成了待发波形帧。
 */
bool ble_link_feed_sample(const ecg_sample_t *s, uint16_t hr_x10, uint8_t flags);

/** 是否有待发帧。 */
bool ble_link_frame_ready(void);

/**
 * @brief 取出待发帧。
 * @param out 输出缓冲；cap 至少 BLE_LINK_MAX_FRAME_BYTES。
 * @return 帧长；无帧或缓冲不足返回 0（帧保留）。
 */
uint16_t ble_link_take_frame(uint8_t *out, uint16_t cap);

/** 直接组一帧波形帧；参数非法返回 0。 */
uint16_t ble_link_build_wave(uint8_t *out, uint16_t cap,
                             uint8_t seq, uint32_t start_index,
                             uint16_t hr_x10, uint8_t flags,
                             const int32_t *uv, uint8_t count);

/** 直接组一帧状态帧；参数非法返回 0。 */
uint16_t ble_link_build_status(uint8_t *out, uint16_t cap,
                               uint8_t seq, uint32_t start_index,
                               uint16_t hr_x10, uint8_t flags);

/** 把 ecg_status_t 映射为帧 flags（V2 第 7.1 节）。 */
uint8_t ble_link_status_flags(const ecg_status_t *st, bool data_overflow);

/**
 * @brief 按当前状态组状态帧并放入待发槽。
 * @return true 已入槽；false 上一帧未取走或参数非法（累加丢帧计数）。
 */
bool ble_link_queue_status(const ecg_status_t *st, bool data_overflow);

/** 因待发帧未取走而丢弃的帧数。 */
uint32_t ble_link_dropped_frames(void);

#endif /* BLE_LINK_H */