/**
 * @file    alarm.h
 * @brief   心率越限告警状态机（V2 第 6.6 / 8.2 节）。
 *
 * 纯 C99 / 零硬件依赖 / 零动态内存；蜂鸣器与 LED 的开关节奏由纯函数给出，
 * 具体 GPIO 由 bsp 层执行。
 *
 * 规则：
 *  - 默认 50~120 BPM，连续 3 次更新越限才进入 HIGH/LOW；
 *  - 回到 [下限+5, 上限-5] 区间自动解除（5 BPM 回差）；
 *  - 短按静音 30 s，期间状态为 SILENCED，30 s 后仍越限则复响；
 *  - 心率无效、导联脱落或告警关闭时立即回到 NORMAL，不响铃。
 */
#ifndef ALARM_H
#define ALARM_H

#include <stdint.h>
#include <stdbool.h>
#include "ecg_types.h"

#define ALARM_LIMIT_MIN_BPM 30u
#define ALARM_LIMIT_MAX_BPM 180u

typedef struct {
    uint16_t low_bpm;    /* 下限，30~180，至少比上限小 5 */
    uint16_t high_bpm;   /* 上限，30~180 */
    bool     enabled;    /* 告警总开关 */
} alarm_config_t;

/** 恢复默认配置（50/120，开启）并清空状态。 */
void alarm_init(void);

/** 配置阈值与开关；参数非法返回 false 且保持原配置。 */
bool alarm_set_config(const alarm_config_t *cfg);

void alarm_get_config(alarm_config_t *cfg);
void alarm_set_enabled(bool enabled);

/**
 * @brief 喂一次心率结果（主循环约每 2 s 调用一次）。
 * @param hr_x10  0.1 BPM；无效时传 ECG_HR_INVALID 且 hr_valid=false。
 * @param hr_valid 心率是否有效。
 * @param lead_off 导联是否脱落（脱落时抑制告警）。
 * @param now_ms   当前毫秒时基。
 */
alarm_state_t alarm_update(uint16_t hr_x10, bool hr_valid,
                           bool lead_off, uint32_t now_ms);

/** 静音 30 s；仅在 HIGH/LOW/SILENCED 时生效。 */
void alarm_mute(uint32_t now_ms);

alarm_state_t alarm_state(void);

/** 蜂鸣器节奏：告警中 100 ms 响、400 ms 停；静音/正常时关闭。 */
bool alarm_buzzer_on(uint32_t now_ms);

/** 指示灯节奏：告警中 5 Hz 闪烁（100 ms 亮 / 100 ms 灭）。 */
bool alarm_led_on(uint32_t now_ms);

#endif /* ALARM_H */