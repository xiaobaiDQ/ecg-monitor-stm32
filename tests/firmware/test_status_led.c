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
    test_priority();
}