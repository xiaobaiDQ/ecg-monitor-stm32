/**
 * @file    test_main.c
 * @brief   主机单测入口：逐个模块运行并在失败时返回非 0。
 */
#include "test_util.h"

int g_assert_count;
int g_fail_count;

void test_report_failure(const char *file, int line, const char *expr)
{
    ++g_fail_count;
    printf("FAIL %s:%d: %s\n", file, line, expr);
}

int main(void)
{
    printf("== ecg-monitor-stm32 firmware host tests ==\n");

    test_crc16_run();
    test_ecg_pipeline_run();
    test_ecg_waveform_run();
    test_ecg_notch_run();
    test_ad8232_scale_run();
    test_ble_link_run();
    test_record_store_run();
    test_hr_detector_run();
    test_alarm_run();
    test_status_led_run();

    printf("assertions: %d, failures: %d\n", g_assert_count, g_fail_count);
    if (g_fail_count == 0) {
        printf("RESULT: PASS\n");
        return 0;
    }
    printf("RESULT: FAIL\n");
    return 1;
}