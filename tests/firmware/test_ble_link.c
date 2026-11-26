/**
 * @file    test_ble_link.c
 * @brief   BLE 组帧：V2 第 7.2 节官方字节向量、2:1 抽点、flags 映射、CRC。
 */
#include "test_util.h"
#include "ble_link.h"
#include "crc16_modbus.h"

#include <string.h>

static int32_t get_s24le(const uint8_t *p)
{
    uint32_t u = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);

    if ((u & 0x00800000u) != 0u) {
        return (int32_t)((int64_t)u - 0x01000000ll);
    }
    return (int32_t)u;
}

static void test_official_vectors(void)
{
    static const uint8_t wave_expected[17] = {
        0xAA, 0x55, 0x11, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00,
        0xD0, 0x02, 0x02, 0xE8, 0x03, 0x00, 0x2D, 0xE9
    };
    static const uint8_t status_expected[14] = {
        0xAA, 0x55, 0x12, 0x05, 0x00, 0x34, 0x12, 0x00,
        0x00, 0xD0, 0x02, 0x03, 0xD9, 0x21
    };
    uint8_t frame[BLE_LINK_MAX_FRAME_BYTES];
    int32_t uv[1] = { 1000 };
    uint16_t len;

    len = ble_link_build_wave(frame, (uint16_t)sizeof(frame), 1u, 0u,
                              720u, ECG_FLAG_RECORDING, uv, 1u);
    TEST_ASSERT_EQ_U16(17u, len);
    TEST_ASSERT(memcmp(frame, wave_expected, sizeof(wave_expected)) == 0);

    len = ble_link_build_status(frame, (uint16_t)sizeof(frame), 5u, 0x1234u,
                                720u, ECG_FLAG_LEAD_OFF | ECG_FLAG_RECORDING);
    TEST_ASSERT_EQ_U16(14u, len);
    TEST_ASSERT(memcmp(frame, status_expected, sizeof(status_expected)) == 0);
}

static void test_build_guards(void)
{
    uint8_t frame[BLE_LINK_MAX_FRAME_BYTES];
    int32_t uv[21];
    uint8_t i;

    for (i = 0u; i < 21u; ++i) {
        uv[i] = 0;
    }

    TEST_ASSERT_EQ_U16(0u, ble_link_build_wave(frame, (uint16_t)sizeof(frame),
                                               0u, 0u, 0u, 0u, uv, 0u));
    TEST_ASSERT_EQ_U16(0u, ble_link_build_wave(frame, (uint16_t)sizeof(frame),
                                               0u, 0u, 0u, 0u, uv, 21u));
    TEST_ASSERT_EQ_U16(0u, ble_link_build_wave(frame, 16u, 0u, 0u, 0u, 0u,
                                               uv, 1u));
    TEST_ASSERT_EQ_U16(0u, ble_link_build_status(frame, 13u, 0u, 0u, 0u, 0u));
    TEST_ASSERT_EQ_U16(0u, ble_link_build_wave(0, (uint16_t)sizeof(frame),
                                               0u, 0u, 0u, 0u, uv, 1u));
}

static void test_decimation_and_frame(void)
{
    uint8_t frame[BLE_LINK_MAX_FRAME_BYTES];
    ecg_sample_t s;
    uint16_t len;
    uint32_t i;
    uint8_t k;

    ble_link_init();

    memset(&s, 0, sizeof(s));
    for (i = 0u; i < 38u; ++i) {
        s.index = i;
        s.uv = (int32_t)(i * 10u);
        TEST_ASSERT(!ble_link_feed_sample(&s, 750u, ECG_FLAG_RECORDING));
    }
    s.index = 38u;
    s.uv = 380;
    TEST_ASSERT(ble_link_feed_sample(&s, 750u, ECG_FLAG_RECORDING));
    TEST_ASSERT(ble_link_frame_ready());

    len = ble_link_take_frame(frame, (uint16_t)sizeof(frame));
    TEST_ASSERT_EQ_U16(BLE_LINK_WAVE_FRAME_BYTES, len);
    TEST_ASSERT_EQ_U8(0xAAu, frame[0]);
    TEST_ASSERT_EQ_U8(0x55u, frame[1]);
    TEST_ASSERT_EQ_U8(0x11u, frame[2]);
    TEST_ASSERT_EQ_U8(20u, frame[4]);
    TEST_ASSERT_EQ_U32(0u, (uint32_t)frame[5] | ((uint32_t)frame[6] << 8) |
                            ((uint32_t)frame[7] << 16) | ((uint32_t)frame[8] << 24));
    TEST_ASSERT_EQ_U16(750u, (uint16_t)((uint16_t)frame[9] | ((uint16_t)frame[10] << 8)));
    TEST_ASSERT_EQ_U8(ECG_FLAG_RECORDING, frame[11]);

    /* 抽点结果应为 0,2,4,...,38（500 SPS -> 250 SPS） */
    for (k = 0u; k < 20u; ++k) {
        TEST_ASSERT_EQ_I32((int32_t)(k * 2u * 10u),
                           get_s24le(&frame[12u + 3u * (uint16_t)k]));
    }

    /* 帧尾 CRC 必须覆盖 ver_type..payload 末尾 */
    TEST_ASSERT_EQ_U16(crc16_modbus(&frame[2], (uint16_t)(len - 4u)),
                       (uint16_t)((uint16_t)frame[len - 2u] |
                                  ((uint16_t)frame[len - 1u] << 8)));
    TEST_ASSERT(!ble_link_frame_ready());

    /* 取走后继续下一帧，序号递增 */
    for (i = 40u; i < 78u; ++i) {
        s.index = i;
        s.uv = (int32_t)i;
        TEST_ASSERT(!ble_link_feed_sample(&s, 750u, 0u));
    }
    s.index = 78u;
    s.uv = 78;
    TEST_ASSERT(ble_link_feed_sample(&s, 750u, 0u));
    len = ble_link_take_frame(frame, (uint16_t)sizeof(frame));
    TEST_ASSERT_EQ_U16(BLE_LINK_WAVE_FRAME_BYTES, len);
    TEST_ASSERT_EQ_U8(1u, frame[3]);
    TEST_ASSERT_EQ_U32(40u, (uint32_t)frame[5] | ((uint32_t)frame[6] << 8) |
                            ((uint32_t)frame[7] << 16) | ((uint32_t)frame[8] << 24));
}

static void test_status_flags_and_queue(void)
{
    ecg_status_t st;
    uint8_t frame[BLE_LINK_MAX_FRAME_BYTES];
    uint16_t len;

    memset(&st, 0, sizeof(st));
    TEST_ASSERT_EQ_U8(0u, ble_link_status_flags(&st, false));

    st.lead_off = 1u;
    st.recording = 1u;
    st.alarm = (uint8_t)ALARM_SILENCED;
    st.sd_state = (uint8_t)SD_NO_CARD;
    TEST_ASSERT_EQ_U8(0x01u | 0x02u | 0x04u | 0x08u | 0x10u | 0x20u,
                      ble_link_status_flags(&st, true));

    st.alarm = (uint8_t)ALARM_NORMAL;
    st.sd_state = (uint8_t)SD_IDLE;
    TEST_ASSERT_EQ_U8(0x01u | 0x02u, ble_link_status_flags(&st, false));

    ble_link_init();
    st.index = 0x1234u;
    st.hr_x10 = 720u;
    st.alarm = (uint8_t)ALARM_NORMAL;
    st.lead_off = 0u;
    st.recording = 1u;
    TEST_ASSERT(ble_link_queue_status(&st, false));
    TEST_ASSERT(ble_link_frame_ready());
    TEST_ASSERT(!ble_link_queue_status(&st, false));
    TEST_ASSERT_EQ_U32(1u, ble_link_dropped_frames());

    len = ble_link_take_frame(frame, (uint16_t)sizeof(frame));
    TEST_ASSERT_EQ_U16(14u, len);
    TEST_ASSERT_EQ_U8(0x12u, frame[2]);
    TEST_ASSERT_EQ_U8(0u, frame[4]);
    TEST_ASSERT_EQ_U32(0x1234u, (uint32_t)frame[5] | ((uint32_t)frame[6] << 8) |
                                ((uint32_t)frame[7] << 16) | ((uint32_t)frame[8] << 24));
    TEST_ASSERT_EQ_U16(720u, (uint16_t)((uint16_t)frame[9] | ((uint16_t)frame[10] << 8)));
    TEST_ASSERT_EQ_U8(ECG_FLAG_RECORDING, frame[11]);
}

void test_ble_link_run(void)
{
    test_official_vectors();
    test_build_guards();
    test_decimation_and_frame();
    test_status_flags_and_queue();
}