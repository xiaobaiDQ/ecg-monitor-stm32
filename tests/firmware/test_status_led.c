/**
 * @file    test_status_led.c
 * @brief   状态指示灯节奏：六种状态、边界与优先级。
 */
#include "test_util.h"
#include "status_led.h"

static status_led_inputs_t make_inputs(bool afe_fault, bool alarm_active,
                                       bool record_error, bool lead_off,
                                       bool recording)
{
    status_led_inputs_t in;

    in.afe_fault = afe_fault;
    in.alarm_active = alarm_active;
    in.record_error = record_error;
    in.lead_off = lead_off;
    in.recording = recording;
    return in;
}

static void test_normal_always_on(void)
{
    status_led_inputs_t in = make_inputs(false, false, false, false, false);

    TEST_ASSERT(status_led_on(&in, 0u));
    TEST_ASSERT(status_led_on(&in, 99u));
    TEST_ASSERT(status_led_on(&in, 500u));
    TEST_ASSERT(status_led_on(&in, 1000u));
    TEST_ASSERT(status_led_on(&in, 0xFFFFFFFFu));
}

static void test_afe_fault(void)
{
    /* 急快闪：亮 50 ms、灭 50 ms。 */
    status_led_inputs_t in = make_inputs(true, false, false, false, false);

    TEST_ASSERT(status_led_on(&in, 0u));
    TEST_ASSERT(status_led_on(&in, 49u));
    TEST_ASSERT(!status_led_on(&in, 50u));
    TEST_ASSERT(!status_led_on(&in, 99u));
    TEST_ASSERT(status_led_on(&in, 100u));
    TEST_ASSERT(!status_led_on(&in, 150u));
}

static void test_alarm(void)
{
    /* 快闪：亮 100 ms、灭 100 ms。 */
    status_led_inputs_t in = make_inputs(false, true, false, false, false);

    TEST_ASSERT(status_led_on(&in, 0u));
    TEST_ASSERT(status_led_on(&in, 99u));
    TEST_ASSERT(!status_led_on(&in, 100u));
    TEST_ASSERT(!status_led_on(&in, 199u));
    TEST_ASSERT(status_led_on(&in, 200u));
}

static void test_record_error(void)
{
    /* 慢闪：亮 500 ms、灭 500 ms。 */
    status_led_inputs_t in = make_inputs(false, false, true, false, false);

    TEST_ASSERT(status_led_on(&in, 0u));
    TEST_ASSERT(status_led_on(&in, 499u));
    TEST_ASSERT(!status_led_on(&in, 500u));
    TEST_ASSERT(!status_led_on(&in, 999u));
    TEST_ASSERT(status_led_on(&in, 1000u));
}

static void test_lead_off(void)
{
    /* 常灭，每秒亮 100 ms。 */
    status_led_inputs_t in = make_inputs(false, false, false, true, false);

    TEST_ASSERT(status_led_on(&in, 0u));
    TEST_ASSERT(status_led_on(&in, 99u));
    TEST_ASSERT(!status_led_on(&in, 100u));
    TEST_ASSERT(!status_led_on(&in, 999u));
    TEST_ASSERT(status_led_on(&in, 1000u));
    TEST_ASSERT(!status_led_on(&in, 1100u));
}

static void test_recording(void)
{
    /* 常亮，每秒灭 100 ms。 */
    status_led_inputs_t in = make_inputs(false, false, false, false, true);

    TEST_ASSERT(!status_led_on(&in, 0u));
    TEST_ASSERT(!status_led_on(&in, 99u));
    TEST_ASSERT(status_led_on(&in, 100u));
    TEST_ASSERT(status_led_on(&in, 999u));
    TEST_ASSERT(!status_led_on(&in, 1000u));
    TEST_ASSERT(status_led_on(&in, 1100u));
}

static void test_wrap_afe_fault(void)
{
    /* 回绕：0xFFFFFFFF 附近取模后仍落在 100 ms 周期的正确相位上。 */
    status_led_inputs_t in = make_inputs(true, false, false, false, false);

    TEST_ASSERT(status_led_on(&in, 0xFFFFFFD1u));   /* 2^32-47 → 49 ms，亮 */
    TEST_ASSERT(!status_led_on(&in, 0xFFFFFFD2u));  /* 2^32-46 → 50 ms，灭 */
    TEST_ASSERT(!status_led_on(&in, 0xFFFFFFFFu));  /* 95 ms，灭 */
    TEST_ASSERT(status_led_on(&in, 0u));            /* 回绕后相位归零，亮 */
    TEST_ASSERT(!status_led_on(&in, 50u));
}

static void test_wrap_alarm(void)
{
    /* 回绕后快闪节奏不跳拍：200 ms 周期，亮 100 ms、灭 100 ms。 */
    status_led_inputs_t in = make_inputs(false, true, false, false, false);

    TEST_ASSERT(status_led_on(&in, 0xFFFFFFA0u));   /* 2^32-96 → 0 ms，亮 */
    TEST_ASSERT(!status_led_on(&in, 0xFFFFFF9Fu));  /* 2^32-97 → 199 ms，灭 */
    TEST_ASSERT(status_led_on(&in, 0xFFFFFFFFu));   /* 95 ms，亮 */
    TEST_ASSERT(status_led_on(&in, 0u));            /* 回绕后相位归零，亮 */
    TEST_ASSERT(!status_led_on(&in, 100u));
}

static void test_wrap_record_error(void)
{
    /* 回绕后慢闪节奏不跳拍：1000 ms 周期，亮 500 ms、灭 500 ms。 */
    status_led_inputs_t in = make_inputs(false, false, true, false, false);

    TEST_ASSERT(status_led_on(&in, 0xFFFFFED8u));   /* 2^32-296 → 0 ms，亮 */
    TEST_ASSERT(!status_led_on(&in, 0xFFFFFED7u));  /* 2^32-297 → 999 ms，灭 */
    TEST_ASSERT(status_led_on(&in, 0xFFFFFFFFu));   /* 295 ms，亮 */
    TEST_ASSERT(status_led_on(&in, 0u));            /* 回绕后相位归零，亮 */
    TEST_ASSERT(!status_led_on(&in, 500u));
}

static void test_wrap_lead_off(void)
{
    /* 回绕后“每秒亮 100 ms”的脉冲位置不变。 */
    status_led_inputs_t in = make_inputs(false, false, false, true, false);

    TEST_ASSERT(!status_led_on(&in, 0xFFFFFED7u));  /* 999 ms，灭 */
    TEST_ASSERT(status_led_on(&in, 0xFFFFFED8u));   /* 2^32-296 → 0 ms，亮 */
    TEST_ASSERT(!status_led_on(&in, 0xFFFFFFFFu));  /* 295 ms，灭 */
    TEST_ASSERT(status_led_on(&in, 0u));            /* 回绕后相位归零，亮 */
    TEST_ASSERT(!status_led_on(&in, 100u));
}

static void test_priority(void)
{
    status_led_inputs_t in;

    /* 前端故障 + 告警：t=75 时故障节奏为灭、告警节奏本应亮，输出必须跟随故障。 */
    in = make_inputs(true, true, false, false, false);
    TEST_ASSERT(!status_led_on(&in, 75u));
    TEST_ASSERT(status_led_on(&in, 25u));

    /* 告警 + 记录中：t=150 时告警为灭、记录中本应常亮，输出必须跟随告警。 */
    in = make_inputs(false, true, false, false, true);
    TEST_ASSERT(!status_led_on(&in, 150u));
    TEST_ASSERT(status_led_on(&in, 50u));

    /* 记录失败 + 电极脱落：t=300 时记录失败为亮、脱落为灭，输出跟随记录失败。 */
    in = make_inputs(false, false, true, true, false);
    TEST_ASSERT(status_led_on(&in, 300u));

    /* 电极脱落 + 记录中：t=50 时脱落为亮、记录中为灭，输出跟随脱落。 */
    in = make_inputs(false, false, false, true, true);
    TEST_ASSERT(status_led_on(&in, 50u));

    /* 六种状态同时成立：跟随最高优先级的前端故障节奏。 */
    in = make_inputs(true, true, true, true, true);
    TEST_ASSERT(!status_led_on(&in, 75u));
    TEST_ASSERT(status_led_on(&in, 100u));
}

void test_status_led_run(void)
{
    test_normal_always_on();
    test_afe_fault();
    test_alarm();
    test_record_error();
    test_lead_off();
    test_recording();
    test_wrap_afe_fault();
    test_wrap_alarm();
    test_wrap_record_error();
    test_wrap_lead_off();
    test_priority();
}