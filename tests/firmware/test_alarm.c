/**
 * @file    test_alarm.c
 * @brief   告警状态机：3 次确认、5 BPM 回差、30 s 静音复响、脱落/无效抑制。
 */
#include "test_util.h"
#include "alarm.h"

static alarm_state_t feed_n(uint16_t hr_x10, bool valid, bool lead_off,
                            uint32_t now_ms, uint8_t times)
{
    alarm_state_t st = ALARM_NORMAL;
    uint8_t i;

    for (i = 0u; i < times; ++i) {
        st = alarm_update(hr_x10, valid, lead_off, now_ms);
    }
    return st;
}

static void test_confirm_and_hysteresis(void)
{
    alarm_init();
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_NORMAL, (uint8_t)alarm_state());

    /* 连续 2 次越限不触发，第 3 次才进入 HIGH */
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_NORMAL, (uint8_t)feed_n(1300u, true, false, 0u, 1u));
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_NORMAL, (uint8_t)feed_n(1300u, true, false, 2000u, 1u));
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_HIGH, (uint8_t)feed_n(1300u, true, false, 4000u, 1u));

    /* 回差：120 的上限要回到 115 及以下才解除 */
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_HIGH, (uint8_t)feed_n(1180u, true, false, 6000u, 1u));
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_HIGH, (uint8_t)feed_n(1160u, true, false, 8000u, 1u));
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_NORMAL, (uint8_t)feed_n(1140u, true, false, 10000u, 1u));

    /* 阈值本身不算越限（严格大于/小于） */
    alarm_init();
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_NORMAL, (uint8_t)feed_n(1200u, true, false, 0u, 3u));

    /* 低心率同理：50 的下限要回到 55 及以上才解除 */
    alarm_init();
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_LOW, (uint8_t)feed_n(400u, true, false, 0u, 3u));
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_LOW, (uint8_t)feed_n(520u, true, false, 2000u, 1u));
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_LOW, (uint8_t)feed_n(540u, true, false, 4000u, 1u));
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_NORMAL, (uint8_t)feed_n(560u, true, false, 6000u, 1u));
}

static void test_suppression(void)
{
    alarm_init();
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_HIGH, (uint8_t)feed_n(1300u, true, false, 0u, 3u));

    /* 心率无效 / 导联脱落：立即回 NORMAL 且不响铃 */
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_NORMAL,
                      (uint8_t)alarm_update(ECG_HR_INVALID, false, false, 3000u));
    TEST_ASSERT(!alarm_buzzer_on(3000u));
    TEST_ASSERT(!alarm_led_on(3000u));

    /* 计数被清零：恢复越限后仍需重新累计 3 次 */
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_NORMAL, (uint8_t)feed_n(1300u, true, false, 4000u, 2u));
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_HIGH, (uint8_t)feed_n(1300u, true, false, 8000u, 1u));

    /* 导联脱落抑制（即使心率数值仍越限） */
    alarm_init();
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_NORMAL, (uint8_t)feed_n(1300u, true, true, 0u, 3u));
    TEST_ASSERT(!alarm_buzzer_on(0u));
}

static void test_mute_and_resume(void)
{
    alarm_init();
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_HIGH, (uint8_t)feed_n(1300u, true, false, 1000u, 3u));

    alarm_mute(1000u);
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_SILENCED, (uint8_t)alarm_state());
    TEST_ASSERT(!alarm_buzzer_on(1000u));
    TEST_ASSERT(!alarm_led_on(1000u));

    /* 30 s 内保持静音 */
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_SILENCED,
                      (uint8_t)alarm_update(1300u, true, false, 1000u + 29999u));
    /* 满 30 s 且仍越限 -> 复响 */
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_HIGH,
                      (uint8_t)alarm_update(1300u, true, false, 1000u + 30000u));

    /* 静音期间心率恢复 -> 解除，不等待 30 s */
    alarm_init();
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_HIGH, (uint8_t)feed_n(1300u, true, false, 0u, 3u));
    alarm_mute(1000u);
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_NORMAL,
                      (uint8_t)alarm_update(700u, true, false, 2000u));

    /* 正常状态下按静音键不改变状态 */
    alarm_init();
    alarm_mute(5000u);
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_NORMAL, (uint8_t)alarm_state());
}

static void test_output_pattern(void)
{
    alarm_init();
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_HIGH, (uint8_t)feed_n(1300u, true, false, 0u, 3u));

    TEST_ASSERT(alarm_buzzer_on(0u));     /* 0~99 ms 响 */
    TEST_ASSERT(!alarm_buzzer_on(100u));  /* 100~499 ms 停 */
    TEST_ASSERT(!alarm_buzzer_on(499u));
    TEST_ASSERT(alarm_buzzer_on(500u));

    TEST_ASSERT(alarm_led_on(0u));        /* 5 Hz：100 ms 亮 / 100 ms 灭 */
    TEST_ASSERT(!alarm_led_on(100u));
    TEST_ASSERT(alarm_led_on(200u));
}

static void test_config(void)
{
    alarm_config_t cfg;

    alarm_init();
    alarm_get_config(&cfg);
    TEST_ASSERT_EQ_U16(50u, cfg.low_bpm);
    TEST_ASSERT_EQ_U16(120u, cfg.high_bpm);
    TEST_ASSERT(cfg.enabled);

    cfg.low_bpm = 60u;
    cfg.high_bpm = 100u;
    cfg.enabled = true;
    TEST_ASSERT(alarm_set_config(&cfg));
    alarm_get_config(&cfg);
    TEST_ASSERT_EQ_U16(60u, cfg.low_bpm);

    /* 下限+5 不得大于上限；越界值一律拒绝 */
    cfg.low_bpm = 50u;
    cfg.high_bpm = 54u;
    TEST_ASSERT(!alarm_set_config(&cfg));
    cfg.low_bpm = 29u;
    cfg.high_bpm = 100u;
    TEST_ASSERT(!alarm_set_config(&cfg));
    cfg.low_bpm = 60u;
    cfg.high_bpm = 181u;
    TEST_ASSERT(!alarm_set_config(&cfg));

    /* 关闭告警后即使越限也不触发 */
    alarm_init();
    alarm_set_enabled(false);
    TEST_ASSERT_EQ_U8((uint8_t)ALARM_NORMAL, (uint8_t)feed_n(1500u, true, false, 0u, 5u));
}

void test_alarm_run(void)
{
    test_confirm_and_hysteresis();
    test_suppression();
    test_mute_and_resume();
    test_output_pattern();
    test_config();
}