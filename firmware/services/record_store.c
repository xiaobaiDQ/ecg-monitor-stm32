/**
 * @file    record_store.c
 * @brief   SD 记录组装实现（字节布局见 V2 第 6.4 / 7.4 节）。
 */
#include "record_store.h"
#include "crc16_modbus.h"

#include <string.h>

#define RECORD_FILE_VERSION     1u
#define RECORD_SAMPLE_RATE_HZ   500u
#define RECORD_CHANNEL_CFG      0x0001u
#define RECORD_GAIN             6u
#define RECORD_INT24_MIN        (-8388608l)
#define RECORD_INT24_MAX        8388607l

static record_store_write_fn s_write;
static void *s_write_ctx;

static uint8_t  s_header[RECORD_STORE_HEADER_BYTES];
static uint8_t  s_block[RECORD_STORE_BLOCK_BYTES];

static bool     s_active;
static bool     s_error;
static uint16_t s_count;
static uint32_t s_seq;
static uint32_t s_written_blocks;
static uint16_t s_hr_x10;
static uint16_t s_flags;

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

static bool write_bytes(const uint8_t *data, uint32_t len)
{
    if ((s_write == 0) || (s_write(s_write_ctx, data, len) == false)) {
        s_error = true;
        s_active = false;
        return false;
    }
    return true;
}

bool record_store_format_name(uint32_t number, char *out, uint32_t out_size)
{
    char name[RECORD_STORE_NAME_BYTES];

    if ((out == 0) || (out_size < RECORD_STORE_NAME_BYTES) ||
        (number < RECORD_STORE_NAME_MIN) || (number > RECORD_STORE_NAME_MAX)) {
        return false;
    }

    name[0] = 'E';
    name[1] = 'C';
    name[2] = 'G';
    name[3] = (char)('0' + ((number / 1000u) % 10u));
    name[4] = (char)('0' + ((number / 100u) % 10u));
    name[5] = (char)('0' + ((number / 10u) % 10u));
    name[6] = (char)('0' + (number % 10u));
    name[7] = '.';
    name[8] = 'E';
    name[9] = 'C';
    name[10] = 'G';
    name[11] = '\0';

    memcpy(out, name, RECORD_STORE_NAME_BYTES);
    return true;
}

bool record_store_pick_filename(record_store_name_exists_fn exists, void *ctx,
                                char *out, uint32_t out_size,
                                uint32_t *number_out)
{
    char name[RECORD_STORE_NAME_BYTES];
    uint32_t number;

    if ((exists == 0) || (out == 0) ||
        (out_size < RECORD_STORE_NAME_BYTES)) {
        return false;
    }

    for (number = RECORD_STORE_NAME_MIN; number <= RECORD_STORE_NAME_MAX; ++number) {
        record_store_name_status_t status;

        if (!record_store_format_name(number, name, sizeof(name))) {
            return false;
        }

        status = exists(ctx, name);
        if (status == RECORD_STORE_NAME_ERROR) {
            /* 卡掉线/卷失效：后续 f_stat 必然失败，立即中止而不是空转数千次。 */
            return false;
        }
        if (status == RECORD_STORE_NAME_FREE) {
            memcpy(out, name, RECORD_STORE_NAME_BYTES);
            if (number_out != 0) {
                *number_out = number;
            }
            return true;
        }
        if (status != RECORD_STORE_NAME_TAKEN) {
            return false;
        }
    }

    return false;
}

sd_state_t record_store_sd_state(bool mounted, bool write_error)
{
    if (write_error) {
        return SD_ERROR;
    }
    return mounted ? SD_IDLE : SD_NO_CARD;
}

static void block_begin(uint32_t start_index)
{
    memset(s_block, 0, sizeof(s_block));
    s_block[0] = 'E';
    s_block[1] = 'B';
    s_block[2] = '0';
    s_block[3] = '1';
    put_u32le(&s_block[4], s_seq);
    put_u32le(&s_block[8], start_index);
    put_u16le(&s_block[12], 0u);
    put_u16le(&s_block[14], s_flags);
    put_u16le(&s_block[16], s_hr_x10);
    s_count = 0u;
}

static bool block_flush(void)
{
    uint16_t crc;

    put_u16le(&s_block[12], s_count);
    put_u16le(&s_block[18], 0u);                 /* reserved 已由 memset 清 0 */
    crc = crc16_modbus(s_block, (uint16_t)(RECORD_STORE_CRC_OFFSET));
    put_u16le(&s_block[RECORD_STORE_CRC_OFFSET], crc);
    put_u16le(&s_block[510], 0u);

    if (!write_bytes(s_block, RECORD_STORE_BLOCK_BYTES)) {
        return false;
    }

    ++s_seq;
    if (s_count == RECORD_STORE_BLOCK_SAMPLES) {
        ++s_written_blocks;
    }
    s_count = 0u;
    return true;
}

bool record_store_init(record_store_write_fn write_fn, void *ctx)
{
    if (write_fn == 0) {
        return false;
    }

    s_write = write_fn;
    s_write_ctx = ctx;
    s_active = false;
    s_error = false;
    s_count = 0u;
    s_seq = 0u;
    s_written_blocks = 0u;
    s_hr_x10 = ECG_HR_INVALID;
    s_flags = 0u;

    memset(s_header, 0, sizeof(s_header));
    memset(s_block, 0, sizeof(s_block));
    return true;
}

bool record_store_start(uint32_t start_uptime_ms)
{
    if (s_write == 0) {
        return false;
    }

    memset(s_header, 0, sizeof(s_header));
    s_header[0] = 'E';
    s_header[1] = 'C';
    s_header[2] = 'G';
    s_header[3] = '1';
    put_u16le(&s_header[4], RECORD_FILE_VERSION);
    put_u16le(&s_header[6], RECORD_STORE_HEADER_BYTES);
    put_u32le(&s_header[8], RECORD_SAMPLE_RATE_HZ);
    put_u32le(&s_header[12], start_uptime_ms);
    put_u16le(&s_header[16], RECORD_CHANNEL_CFG);
    s_header[18] = RECORD_GAIN;
    /* 19..63 reserved = 0（memset 已完成） */

    s_error = false;
    s_seq = 0u;
    s_count = 0u;
    s_written_blocks = 0u;
    s_active = true;

    if (!write_bytes(s_header, RECORD_STORE_HEADER_BYTES)) {
        return false;
    }

    return true;
}

void record_store_set_context(uint16_t hr_x10, uint16_t flags)
{
    s_hr_x10 = hr_x10;
    s_flags = flags;
}

bool record_store_feed(const ecg_sample_t *s)
{
    int32_t uv;

    if ((s == 0) || !s_active || s_error) {
        return false;
    }

    if (s_count == 0u) {
        block_begin(s->index);
    }

    uv = s->uv;
    if (uv < RECORD_INT24_MIN) {
        uv = RECORD_INT24_MIN;
    } else if (uv > RECORD_INT24_MAX) {
        uv = RECORD_INT24_MAX;
    }
    put_s24le(&s_block[RECORD_STORE_SAMPLE_OFFSET +
                       RECORD_STORE_SAMPLE_BYTES * (uint32_t)s_count],
              uv);
    ++s_count;

    if (s_count >= RECORD_STORE_BLOCK_SAMPLES) {
        if (!block_flush()) {
            return false;
        }
    }

    return true;
}

bool record_store_stop(void)
{
    bool ok = true;

    if (!s_active) {
        return !s_error;
    }

    if (s_count > 0u) {
        ok = block_flush();
    }
    s_active = false;
    return ok && !s_error;
}

bool record_store_active(void)
{
    return s_active;
}

bool record_store_has_error(void)
{
    return s_error;
}

uint32_t record_store_block_count(void)
{
    return s_written_blocks;
}