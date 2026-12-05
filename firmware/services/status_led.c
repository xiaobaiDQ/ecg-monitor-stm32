/**
 * @file    status_led.c
 * @brief   板载状态指示灯的亮灭状态机实现。
 *
 * 每个节奏周期内 [0, ON_MS) 为亮；周期与亮/灭时长见 tasks/T-010.md 3.1 节。
 */
#include "status_led.h"

/* 1. 心电前端故障：亮 50 ms、灭 50 ms。 */
#define STATUS_LED_FAULT_PERIOD_MS      100u
#define STATUS_LED_FAULT_ON_MS          50u

/* 2. 心率告警：亮 100 ms、灭 100 ms。 */
#define STATUS_LED_ALARM_PERIOD_MS      200u
#define STATUS_LED_ALARM_ON_MS          100u

/* 3. 记录失败：亮 500 ms、灭 500 ms。 */
#define STATUS_LED_RECORD_ERR_PERIOD_MS 1000u
#define STATUS_LED_RECORD_ERR_ON_MS     500u

/* 4. 电极脱落：常灭，每秒亮 100 ms。 */
#define STATUS_LED_LEAD_OFF_PERIOD_MS   1000u
#define STATUS_LED_LEAD_OFF_ON_MS       100u

/* 5. 正在记录：常亮，每秒灭 100 ms。 */
#define STATUS_LED_RECORDING_PERIOD_MS  1000u
#define STATUS_LED_RECORDING_OFF_MS     100u

/** 周期内前 on_ms 毫秒为亮。 */
static bool phase_on(uint32_t now_ms, uint32_t period_ms, uint32_t on_ms)
{
    return (now_ms % period_ms) < on_ms;
}

bool status_led_on(const status_led_inputs_t *in, uint32_t now_ms)
{
    if (in->afe_fault) {
        return phase_on(now_ms, STATUS_LED_FAULT_PERIOD_MS,
                        STATUS_LED_FAULT_ON_MS);
    }
    if (in->alarm_active) {
        return phase_on(now_ms, STATUS_LED_ALARM_PERIOD_MS,
                        STATUS_LED_ALARM_ON_MS);
    }
    if (in->record_error) {
        return phase_on(now_ms, STATUS_LED_RECORD_ERR_PERIOD_MS,
                        STATUS_LED_RECORD_ERR_ON_MS);
    }
    if (in->lead_off) {
        return phase_on(now_ms, STATUS_LED_LEAD_OFF_PERIOD_MS,
                        STATUS_LED_LEAD_OFF_ON_MS);
    }
    if (in->recording) {
        return !phase_on(now_ms, STATUS_LED_RECORDING_PERIOD_MS,
                         STATUS_LED_RECORDING_OFF_MS);
    }
    return true;
}