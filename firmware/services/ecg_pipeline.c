/**
 * @file    ecg_pipeline.c
 * @brief   采样管道实现。
 */
#include "ecg_pipeline.h"

#if (ECG_PIPELINE_CAPACITY & (ECG_PIPELINE_CAPACITY - 1u)) != 0u
#error "ECG_PIPELINE_CAPACITY must be a power of two"
#endif

#define ECG_RING_MASK (ECG_PIPELINE_CAPACITY - 1u)

/* 样本值、每样本 flags、每样本全局序号分开存放（避免 ecg_sample_t 的结构体填充）：
   uv 2 KB + flags 512 B + index 2 KB = 4.5 KB 静态 RAM。 */
static int32_t  s_uv[ECG_PIPELINE_CAPACITY];
static uint8_t  s_flags[ECG_PIPELINE_CAPACITY];
static uint32_t s_index[ECG_PIPELINE_CAPACITY];

static volatile uint16_t s_head;      /* 中断只写 */
static volatile uint16_t s_tail;      /* 主循环只写 */

/* s_next_index / s_overflow_count：中断上下文写、主循环读（全局序号与统计），
   故加 volatile；32 位对齐访问在 Cortex-M3 上原子，且单写者（中断），无需临界区。 */
static volatile uint32_t s_next_index;     /* 写：中断；读：主循环 */
static volatile uint32_t s_overflow_count; /* 写：中断；读：主循环 */
static volatile uint8_t s_overflow_flag;   /* 写：中断；读/清：主循环 */

static volatile uint8_t s_lead_off_raw;
static volatile uint8_t s_lead_off;
static uint16_t s_off_samples;
static uint16_t s_on_samples;

int32_t raw24_to_code(const uint8_t b[3])
{
    uint32_t u;

    if (b == 0) {
        return 0;
    }

    u = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16);
    if ((u & 0x00800000u) != 0u) {
        return (int32_t)((int64_t)u - 0x01000000ll);
    }
    return (int32_t)u;
}

int32_t raw24_to_uv(const uint8_t b[3])
{
    int32_t code = raw24_to_code(b);

    return (int32_t)(((int64_t)code * 481ll) / 10000ll);
}

void ecg_pipeline_init(void)
{
    uint16_t i;

    s_head = 0u;
    s_tail = 0u;
    s_next_index = 0u;
    s_overflow_count = 0u;
    s_overflow_flag = 0u;
    s_lead_off_raw = 0u;
    s_lead_off = 0u;
    s_off_samples = 0u;
    s_on_samples = 0u;

    for (i = 0u; i < ECG_PIPELINE_CAPACITY; ++i) {
        s_uv[i] = 0;
        s_flags[i] = 0u;
        s_index[i] = 0u;
    }
}

void ecg_pipeline_note_lead_off(bool raw_off)
{
    s_lead_off_raw = raw_off ? 1u : 0u;
}

static void lead_off_debounce_step(void)
{
    if (s_lead_off_raw != 0u) {
        s_on_samples = 0u;
        if (s_off_samples < 0xFFFFu) {
            ++s_off_samples;
        }
        if (s_off_samples >= ECG_PIPELINE_LEAD_OFF_CONFIRM_SAMPLES) {
            s_lead_off = 1u;
        }
    } else {
        s_off_samples = 0u;
        if (s_on_samples < 0xFFFFu) {
            ++s_on_samples;
        }
        if (s_on_samples >= ECG_PIPELINE_LEAD_OFF_RECOVER_SAMPLES) {
            s_lead_off = 0u;
        }
    }
}

bool ecg_pipeline_push_from_isr(const uint8_t raw[9])
{
    int32_t code;
    int32_t uv;
    bool saturated;

    if (raw == 0) {
        return false;
    }

    code = raw24_to_code(&raw[3]);          /* 通道 1（CH2 未使用） */
    uv = (int32_t)(((int64_t)code * 481ll) / 10000ll);
    saturated = ((code >= ECG_PIPELINE_SATURATION_CODE) ||
                 (code <= -ECG_PIPELINE_SATURATION_CODE));

    return ecg_pipeline_push_uv_from_isr(uv, saturated);
}

bool ecg_pipeline_push_uv_from_isr(int32_t uv, bool saturated)
{
    uint8_t flags = 0u;
    uint16_t used;
    uint16_t slot;
    uint32_t sample_index;

    lead_off_debounce_step();

    if (saturated) {
        flags |= ECG_SAMPLE_FLAG_SATURATED;
    }
    if (s_lead_off != 0u) {
        flags |= ECG_SAMPLE_FLAG_LEAD_OFF;
    }

    /* 全局序号对收到的每一帧递增：缓冲满丢样本时序号出现空洞，
       上位机据此统计丢样，而不是把丢失伪装成连续。 */
    sample_index = s_next_index;
    ++s_next_index;

    used = (uint16_t)(s_head - s_tail);
    if (used >= (uint16_t)ECG_PIPELINE_CAPACITY) {
        ++s_overflow_count;
        s_overflow_flag = 1u;
        return false;
    }

    slot = (uint16_t)(s_head & ECG_RING_MASK);
    s_uv[slot] = uv;
    s_flags[slot] = flags;
    s_index[slot] = sample_index;

    s_head = (uint16_t)(s_head + 1u);
    return true;
}

bool ecg_pipeline_pop(ecg_sample_t *out)
{
    uint16_t slot;

    if (out == 0) {
        return false;
    }
    if (s_head == s_tail) {
        return false;
    }

    slot = (uint16_t)(s_tail & ECG_RING_MASK);
    out->uv = s_uv[slot];
    out->flags = s_flags[slot];
    out->index = s_index[slot];

    s_tail = (uint16_t)(s_tail + 1u);
    return true;
}

uint32_t ecg_pipeline_overflow_count(void)
{
    return s_overflow_count;
}

bool ecg_pipeline_take_overflow_flag(void)
{
    bool flagged = (s_overflow_flag != 0u);

    s_overflow_flag = 0u;
    return flagged;
}

bool ecg_pipeline_lead_off(void)
{
    return (s_lead_off != 0u);
}

uint32_t ecg_pipeline_total_samples(void)
{
    return s_next_index;
}

uint16_t ecg_pipeline_count(void)
{
    return (uint16_t)(s_head - s_tail);
}