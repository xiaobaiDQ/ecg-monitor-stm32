/**
 * @file    alarm.c
 * @brief   心率越限告警状态机实现。
 */
#include "alarm.h"

#define ALARM_HYSTERESIS_BPM    5u
#define ALARM_CONFIRM_COUNT     3u
#define ALARM_MUTE_MS           30000u
#define ALARM_BUZZER_PERIOD_MS  500u
#define ALARM_BUZZER_ON_MS      100u
#define ALARM_LED_PERIOD_MS     200u
#define ALARM_LED_ON_MS         100u

static alarm_config_t s_cfg;
static alarm_state_t  s_state;
static uint8_t        s_over_count;
static uint32_t       s_mute_start_ms;

static bool is_active_state(alarm_state_t st)
{
    return (st == ALARM_HIGH) || (st == ALARM_LOW) || (st == ALARM_SILENCED);
}

void alarm_init(void)
{
    s_cfg.low_bpm = 50u;
    s_cfg.high_bpm = 120u;
    s_cfg.enabled = true;
    s_state = ALARM_NORMAL;
    s_over_count = 0u;
    s_mute_start_ms = 0u;
}

bool alarm_set_config(const alarm_config_t *cfg)
{
    if (cfg == 0) {
        return false;
    }
    if ((cfg->low_bpm < ALARM_LIMIT_MIN_BPM) ||
        (cfg->high_bpm > ALARM_LIMIT_MAX_BPM) ||
        (cfg->low_bpm + ALARM_HYSTERESIS_BPM > cfg->high_bpm)) {
        return false;
    }

    s_cfg = *cfg;
    if (!s_cfg.enabled) {
        s_state = ALARM_NORMAL;
        s_over_count = 0u;
    }
    return true;
}

void alarm_get_config(alarm_config_t *cfg)
{
    if (cfg != 0) {
        *cfg = s_cfg;
    }
}

void alarm_set_enabled(bool enabled)
{
    s_cfg.enabled = enabled;
    if (!enabled) {
        s_state = ALARM_NORMAL;
        s_over_count = 0u;
    }
}

alarm_state_t alarm_update(uint16_t hr_x10, bool hr_valid,
                           bool lead_off, uint32_t now_ms)
{
    bool too_high;
    bool too_low;

    if (!s_cfg.enabled || !hr_valid || lead_off ||
        (hr_x10 == ECG_HR_INVALID)) {
        s_state = ALARM_NORMAL;
        s_over_count = 0u;
        return s_state;
    }

    too_high = (hr_x10 > (uint16_t)(s_cfg.high_bpm * 10u));
    too_low  = (hr_x10 < (uint16_t)(s_cfg.low_bpm * 10u));

    switch (s_state) {
    case ALARM_HIGH:
        /* 回差：回到上限-5 BPM 及以下才解除。 */
        if (hr_x10 <= (uint16_t)((s_cfg.high_bpm - ALARM_HYSTERESIS_BPM) * 10u)) {
            s_state = ALARM_NORMAL;
            s_over_count = 0u;
        }
        break;

    case ALARM_LOW:
        /* 回差：回到下限+5 BPM 及以上才解除。 */
        if (hr_x10 >= (uint16_t)((s_cfg.low_bpm + ALARM_HYSTERESIS_BPM) * 10u)) {
            s_state = ALARM_NORMAL;
            s_over_count = 0u;
        }
        break;

    case ALARM_SILENCED:
        if (!too_high && !too_low) {
            s_state = ALARM_NORMAL;
            s_over_count = 0u;
        } else if ((uint32_t)(now_ms - s_mute_start_ms) >= ALARM_MUTE_MS) {
            /* 静音期满仍越限：恢复提示。 */
            s_state = too_high ? ALARM_HIGH : ALARM_LOW;
        }
        break;

    case ALARM_NORMAL:
    default:
        if (too_high || too_low) {
            if (s_over_count < 0xFFu) {
                ++s_over_count;
            }
            if (s_over_count >= ALARM_CONFIRM_COUNT) {
                s_state = too_high ? ALARM_HIGH : ALARM_LOW;
            }
        } else {
            s_over_count = 0u;
        }
        break;
    }

    return s_state;
}

void alarm_mute(uint32_t now_ms)
{
    if (is_active_state(s_state)) {
        s_state = ALARM_SILENCED;
        s_mute_start_ms = now_ms;
    }
}

alarm_state_t alarm_state(void)
{
    return s_state;
}

bool alarm_buzzer_on(uint32_t now_ms)
{
    if ((s_state != ALARM_HIGH) && (s_state != ALARM_LOW)) {
        return false;
    }
    return ((now_ms % ALARM_BUZZER_PERIOD_MS) < ALARM_BUZZER_ON_MS);
}

bool alarm_led_on(uint32_t now_ms)
{
    if ((s_state != ALARM_HIGH) && (s_state != ALARM_LOW)) {
        return false;
    }
    return ((now_ms % ALARM_LED_PERIOD_MS) < ALARM_LED_ON_MS);
}