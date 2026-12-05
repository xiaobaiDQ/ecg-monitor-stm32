/**
 * @file    status_led.h
 * @brief   板载状态指示灯的亮灭状态机（纯 C99，无硬件依赖）。
 *
 * 按 tasks/T-010.md 3.1 节的节奏表，由各状态的布尔快照决定此刻灯亮还是灭。
 * 优先级从高到低：前端故障 > 心率告警 > 记录失败 > 电极脱落 > 正在记录 > 正常。
 * 具体 GPIO 与有效电平由 LED 驱动按 board_config.h 执行。
 */
#ifndef STATUS_LED_H
#define STATUS_LED_H

#include <stdint.h>
#include <stdbool.h>

/** 指示灯状态输入：每项对应一种设备状态，true 表示该状态成立。 */
typedef struct {
    bool afe_fault;      /* 心电前端故障（s_afe_fault 非 0） */
    bool alarm_active;   /* 心率告警处于触发状态（含静音） */
    bool record_error;   /* 记录失败（s_sd_write_error 非 0） */
    bool lead_off;       /* 电极脱落 */
    bool recording;      /* 正在记录 */
} status_led_inputs_t;

/**
 * @brief  计算此刻指示灯应亮还是灭。
 * @param  in     各状态的布尔快照（不得为 NULL）。
 * @param  now_ms 当前毫秒时基；按周期取模，允许计数回绕。
 * @return true 表示灯亮，false 表示灯灭。
 */
bool status_led_on(const status_led_inputs_t *in, uint32_t now_ms);

#endif /* STATUS_LED_H */