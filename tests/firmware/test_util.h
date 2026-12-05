/**
 * @file    test_util.h
 * @brief   极简主机测试框架：只依赖 stdio，失败逐条打印 file:line。
 */
#ifndef TEST_UTIL_H
#define TEST_UTIL_H

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

extern int g_assert_count;
extern int g_fail_count;

void test_report_failure(const char *file, int line, const char *expr);

#define TEST_ASSERT(cond)                                              \
    do {                                                               \
        ++g_assert_count;                                              \
        if (!(cond)) {                                                 \
            test_report_failure(__FILE__, __LINE__, #cond);            \
        }                                                              \
    } while (0)

#define TEST_ASSERT_EQ_U32(exp, act)                                   \
    do {                                                               \
        uint32_t e_ = (uint32_t)(exp);                                 \
        uint32_t a_ = (uint32_t)(act);                                 \
        ++g_assert_count;                                              \
        if (e_ != a_) {                                                \
            ++g_fail_count;                                            \
            printf("FAIL %s:%d: %s == %s (expected %lu / 0x%08lX, actual %lu / 0x%08lX)\n", \
                   __FILE__, __LINE__, #exp, #act,                     \
                   (unsigned long)e_, (unsigned long)e_,               \
                   (unsigned long)a_, (unsigned long)a_);              \
        }                                                              \
    } while (0)

#define TEST_ASSERT_EQ_I32(exp, act)                                   \
    do {                                                               \
        int32_t e_ = (int32_t)(exp);                                   \
        int32_t a_ = (int32_t)(act);                                   \
        ++g_assert_count;                                              \
        if (e_ != a_) {                                                \
            ++g_fail_count;                                            \
            printf("FAIL %s:%d: %s == %s (expected %ld, actual %ld)\n", \
                   __FILE__, __LINE__, #exp, #act,                     \
                   (long)e_, (long)a_);                                \
        }                                                              \
    } while (0)

#define TEST_ASSERT_EQ_U16(exp, act) TEST_ASSERT_EQ_U32((uint16_t)(exp), (uint16_t)(act))
#define TEST_ASSERT_EQ_U8(exp, act)  TEST_ASSERT_EQ_U32((uint8_t)(exp), (uint8_t)(act))

void test_crc16_run(void);
void test_ecg_pipeline_run(void);
void test_ecg_waveform_run(void);
void test_ecg_notch_run(void);
void test_ad8232_scale_run(void);
void test_ble_link_run(void);
void test_record_store_run(void);
void test_hr_detector_run(void);
void test_alarm_run(void);
void test_status_led_run(void);

#endif /* TEST_UTIL_H */