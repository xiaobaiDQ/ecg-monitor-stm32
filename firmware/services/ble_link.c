/**
 * @file    ble_link.c
 * @brief   BLE 上行帧组帧实现。
 */
#include "ble_link.h"
#include "crc16_modbus.h"

#include <string.h>

#define BLE_VER_TYPE_WAVE   ((uint8_t)((1u << 4) | BLE_LINK_TYPE_WAVE))
#define BLE_VER_TYPE_STATUS ((uint8_t)((1u << 4) | BLE_LINK_TYPE_STATUS))
#define BLE_HEADER_BYTES    12u
#define BLE_CRC_BYTES       2u

static int32_t  s_wave_uv[BLE_LINK_FRAME_SAMPLES];
static uint8_t  s_wave_count;
static uint8_t  s_wave_flags;
static uint32_t s_wave_start_index;
static uint16_t s_wave_hr_x10;

static uint8_t  s_pending[BLE_LINK_MAX_FRAME_BYTES];
static uint16_t s_pending_len;
static uint8_t  s_seq;
static uint32_t s_dropped;

static void put_u16le(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void put_u32le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void put_s24le(uint8_t *p, int32_t v)
{
    uint32_t u = (uint32_t)v & 0x00FFFFFFu;

    p[0] = (uint8_t)(u & 0xFFu);
    p[1] = (uint8_t)((u >> 8) & 0xFFu);
    p[2] = (uint8_t)((u >> 16) & 0xFFu);
}

/* 组装公共头并返回帧长；CRC 覆盖 ver_type 起至 payload 末尾。 */
static uint16_t frame_seal(uint8_t *out, uint16_t len)
{
    uint16_t crc;

    crc = crc16_modbus(&out[2], (uint16_t)(len - 4u));
    put_u16le(&out[len - 2u], crc);
    return len;
}

void ble_link_init(void)
{
    uint8_t i;

    for (i = 0u; i < BLE_LINK_FRAME_SAMPLES; ++i) {
        s_wave_uv[i] = 0;
    }
    s_wave_count = 0u;
    s_wave_flags = 0u;
    s_wave_start_index = 0u;
    s_wave_hr_x10 = ECG_HR_INVALID;

    s_pending_len = 0u;
    s_seq = 0u;
    s_dropped = 0u;
}

uint16_t ble_link_build_wave(uint8_t *out, uint16_t cap,
                             uint8_t seq, uint32_t start_index,
                             uint16_t hr_x10, uint8_t flags,
                             const int32_t *uv, uint8_t count)
{
    uint16_t len;
    uint8_t i;

    if ((out == 0) || (uv == 0) || (count == 0u) ||
        (count > BLE_LINK_MAX_SAMPLES)) {
        return 0u;
    }

    len = (uint16_t)(14u + 3u * (uint16_t)count);
    if (cap < len) {
        return 0u;
    }

    out[0] = BLE_LINK_SOF0;
    out[1] = BLE_LINK_SOF1;
    out[2] = BLE_VER_TYPE_WAVE;
    out[3] = seq;
    out[4] = count;
    put_u32le(&out[5], start_index);
    put_u16le(&out[9], hr_x10);
    out[11] = flags;
    for (i = 0u; i < count; ++i) {
        put_s24le(&out[BLE_HEADER_BYTES + 3u * (uint16_t)i], uv[i]);
    }

    return frame_seal(out, len);
}

uint16_t ble_link_build_status(uint8_t *out, uint16_t cap,
                               uint8_t seq, uint32_t start_index,
                               uint16_t hr_x10, uint8_t flags)
{
    if ((out == 0) || (cap < BLE_LINK_STATUS_FRAME_BYTES)) {
        return 0u;
    }

    out[0] = BLE_LINK_SOF0;
    out[1] = BLE_LINK_SOF1;
    out[2] = BLE_VER_TYPE_STATUS;
    out[3] = seq;
    out[4] = 0u;
    put_u32le(&out[5], start_index);
    put_u16le(&out[9], hr_x10);
    out[11] = flags;

    return frame_seal(out, BLE_LINK_STATUS_FRAME_BYTES);
}

bool ble_link_feed_sample(const ecg_sample_t *s, uint16_t hr_x10, uint8_t flags)
{
    if (s == 0) {
        return false;
    }

    /* 2:1 抽点：只发偶数全局序号（500 SPS -> 250 SPS）。 */
    if ((s->index & 1u) != 0u) {
        return false;
    }

    if (s_pending_len != 0u) {
        ++s_dropped;
        return false;
    }

    if (s_wave_count == 0u) {
        s_wave_start_index = s->index;
    }

    s_wave_uv[s_wave_count] = s->uv;
    s_wave_hr_x10 = hr_x10;
    s_wave_flags |= flags;
    ++s_wave_count;

    if (s_wave_count >= BLE_LINK_FRAME_SAMPLES) {
        s_pending_len = ble_link_build_wave(s_pending, (uint16_t)sizeof(s_pending),
                                            s_seq, s_wave_start_index,
                                            s_wave_hr_x10, s_wave_flags,
                                            s_wave_uv, s_wave_count);
        s_wave_count = 0u;
        s_wave_flags = 0u;
        ++s_seq;
        return (s_pending_len != 0u);
    }

    return false;
}

bool ble_link_frame_ready(void)
{
    return (s_pending_len != 0u);
}

uint16_t ble_link_take_frame(uint8_t *out, uint16_t cap)
{
    uint16_t len = s_pending_len;

    if ((len == 0u) || (out == 0) || (cap < len)) {
        return 0u;
    }

    memcpy(out, s_pending, len);
    s_pending_len = 0u;
    return len;
}

uint8_t ble_link_status_flags(const ecg_status_t *st, bool data_overflow)
{
    uint8_t flags = 0u;

    if (st == 0) {
        return 0u;
    }

    if (st->lead_off != 0u) {
        flags |= ECG_FLAG_LEAD_OFF;
    }
    if (st->recording != 0u) {
        flags |= ECG_FLAG_RECORDING;
    }
    if ((st->alarm == (uint8_t)ALARM_HIGH) ||
        (st->alarm == (uint8_t)ALARM_LOW) ||
        (st->alarm == (uint8_t)ALARM_SILENCED)) {
        flags |= ECG_FLAG_ALARM_ACTIVE;
    }
    if (st->alarm == (uint8_t)ALARM_SILENCED) {
        flags |= ECG_FLAG_ALARM_MUTED;
    }
    if ((st->sd_state == (uint8_t)SD_NO_CARD) ||
        (st->sd_state == (uint8_t)SD_ERROR) ||
        (st->sd_state == (uint8_t)SD_FULL)) {
        flags |= ECG_FLAG_SD_FAULT;
    }
    if (data_overflow) {
        flags |= ECG_FLAG_DATA_OVERFLOW;
    }

    return (uint8_t)(flags & (uint8_t)~ECG_FLAG_RESERVED_MASK);
}

bool ble_link_queue_status(const ecg_status_t *st, bool data_overflow)
{
    uint8_t flags;
    uint16_t len;

    if (st == 0) {
        return false;
    }
    if (s_pending_len != 0u) {
        ++s_dropped;
        return false;
    }

    flags = ble_link_status_flags(st, data_overflow);
    len = ble_link_build_status(s_pending, (uint16_t)sizeof(s_pending),
                                s_seq, st->index, st->hr_x10, flags);
    if (len == 0u) {
        ++s_dropped;
        return false;
    }

    s_pending_len = len;
    ++s_seq;
    return true;
}

uint32_t ble_link_dropped_frames(void)
{
    return s_dropped;
}