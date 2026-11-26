/**
 * @file    hr_detector.c
 * @brief   定点简化 Pan-Tompkins 实现。
 */
#include "hr_detector.h"

#define HR_BASELINE_LEN         200u    /* 0.4 s @500 SPS */
#define HR_MA_LEN               5u      /* 5 点平滑 */
#define HR_INTEG_LEN            75u     /* 150 ms 积分窗 */
#define HR_REFRACTORY_SAMPLES   63u     /* 126 ms，对应最高约 240 BPM */
#define HR_WARMUP_SAMPLES       250u    /* 0.5 s 学习期 */
#define HR_RR_MIN_MS            250u    /* 240 BPM */
#define HR_RR_MAX_MS            2000u   /* 30 BPM */
#define HR_RR_HISTORY           5u
#define HR_PEAK_SEARCH_SAMPLES  20u     /* 峰值精修窗 40 ms */

static int32_t  s_baseline[HR_BASELINE_LEN];
static int32_t  s_baseline_sum;
static uint16_t s_baseline_pos;

static int32_t  s_hp_hist[HR_MA_LEN];
static uint16_t s_hp_pos;
static int32_t  s_hp_sum;

static int32_t  s_lp_hist[5];           /* [0]=lp[n] .. [4]=lp[n-4] */

static int64_t  s_integ_hist[HR_INTEG_LEN];
static uint16_t s_integ_pos;
static int64_t  s_integ_sum;

static uint32_t s_n;                    /* 已处理样本数（含坏样本） */
static int64_t  s_prev_integ;
static int64_t  s_spki;
static int64_t  s_npki;
static int64_t  s_init_max;
static bool     s_warmed;

static uint32_t s_last_peak_pos;
static bool     s_have_peak;

static bool     s_in_candidate;
static int64_t  s_cand_max;
static uint32_t s_cand_pos;
static uint16_t s_cand_left;

static uint16_t s_rr[HR_RR_HISTORY];
static uint8_t  s_rr_count;

static uint16_t s_hr_x10;
static uint16_t s_rr_ms;

static uint16_t median_copy(const uint16_t *src, uint8_t count)
{
    uint16_t a[HR_RR_HISTORY];
    uint8_t i;
    uint8_t j;

    for (i = 0u; i < count; ++i) {
        a[i] = src[i];
    }
    for (i = 1u; i < count; ++i) {
        uint16_t key = a[i];
        j = i;
        while ((j > 0u) && (a[j - 1u] > key)) {
            a[j] = a[j - 1u];
            --j;
        }
        a[j] = key;
    }
    return a[count / 2u];
}

static void rr_push(uint16_t rr)
{
    uint8_t i;

    if (s_rr_count < HR_RR_HISTORY) {
        s_rr[s_rr_count] = rr;
        ++s_rr_count;
    } else {
        for (i = 1u; i < HR_RR_HISTORY; ++i) {
            s_rr[i - 1u] = s_rr[i];
        }
        s_rr[HR_RR_HISTORY - 1u] = rr;
    }
}

static void finish_candidate(void)
{
    uint32_t rr;

    s_in_candidate = false;
    s_spki += (s_cand_max - s_spki) / 4;

    if (s_have_peak) {
        rr = (s_cand_pos - s_last_peak_pos) * (1000u / HR_DETECTOR_FS_HZ);
        if ((rr >= HR_RR_MIN_MS) && (rr <= HR_RR_MAX_MS)) {
            rr_push((uint16_t)rr);
            if (s_rr_count >= 3u) {
                s_rr_ms = median_copy(s_rr, s_rr_count);
                s_hr_x10 = (uint16_t)(600000u / (uint32_t)s_rr_ms);
            }
        }
    }

    s_last_peak_pos = s_cand_pos;
    s_have_peak = true;
}

void hr_detector_init(void)
{
    uint16_t i;

    for (i = 0u; i < HR_BASELINE_LEN; ++i) {
        s_baseline[i] = 0;
    }
    s_baseline_sum = 0;
    s_baseline_pos = 0u;

    for (i = 0u; i < HR_MA_LEN; ++i) {
        s_hp_hist[i] = 0;
    }
    s_hp_pos = 0u;
    s_hp_sum = 0;

    for (i = 0u; i < 5u; ++i) {
        s_lp_hist[i] = 0;
    }

    for (i = 0u; i < HR_INTEG_LEN; ++i) {
        s_integ_hist[i] = 0;
    }
    s_integ_pos = 0u;
    s_integ_sum = 0;

    s_n = 0u;
    s_prev_integ = 0;
    s_spki = 0;
    s_npki = 0;
    s_init_max = 0;
    s_warmed = false;

    s_last_peak_pos = 0u;
    s_have_peak = false;

    s_in_candidate = false;
    s_cand_max = 0;
    s_cand_pos = 0u;
    s_cand_left = 0u;

    for (i = 0u; i < HR_RR_HISTORY; ++i) {
        s_rr[i] = 0u;
    }
    s_rr_count = 0u;
    s_hr_x10 = ECG_HR_INVALID;
    s_rr_ms = 0u;
}

void hr_detector_feed(const ecg_sample_t *s)
{
    int32_t x;
    int32_t hp;
    int32_t lp;
    int32_t d;
    int64_t sq;
    int64_t integ;
    int64_t threshold;

    if (s == 0) {
        return;
    }

    x = s->uv;

    /* 1. 基线去除：减去最近 200 点（0.4 s）均值，等效 0.4 s 高通。
       说明：V2 6.2 写作 x[n]-x[n-200]；直接延迟相减会把 QRS 以负像复制到
       400 ms 之后并造成双倍计数，故按同一 0.4 s 基线意图实现为滑动均值相减。 */
    hp = x - (s_baseline_sum / (int32_t)HR_BASELINE_LEN);
    s_baseline_sum -= s_baseline[s_baseline_pos];
    s_baseline[s_baseline_pos] = x;
    s_baseline_sum += x;
    s_baseline_pos = (uint16_t)((s_baseline_pos + 1u) % HR_BASELINE_LEN);

    /* 2. 5 点滑动平均 */
    s_hp_sum -= s_hp_hist[s_hp_pos];
    s_hp_hist[s_hp_pos] = hp;
    s_hp_sum += hp;
    s_hp_pos = (uint16_t)((s_hp_pos + 1u) % HR_MA_LEN);
    lp = s_hp_sum / (int32_t)HR_MA_LEN;

    /* 3. 微分：d[n] = (2*lp[n] + lp[n-1] - lp[n-3] - 2*lp[n-4]) / 8 */
    s_lp_hist[4] = s_lp_hist[3];
    s_lp_hist[3] = s_lp_hist[2];
    s_lp_hist[2] = s_lp_hist[1];
    s_lp_hist[1] = s_lp_hist[0];
    s_lp_hist[0] = lp;
    d = (2 * s_lp_hist[0] + s_lp_hist[1] - s_lp_hist[3] - 2 * s_lp_hist[4]) / 8;

    /* 4. 平方（64 位中间量） */
    sq = (int64_t)d * (int64_t)d;

    /* 5. 75 点积分 */
    s_integ_sum -= s_integ_hist[s_integ_pos];
    s_integ_hist[s_integ_pos] = sq;
    s_integ_sum += sq;
    s_integ_pos = (uint16_t)((s_integ_pos + 1u) % HR_INTEG_LEN);
    integ = s_integ_sum;

    ++s_n;

    /* 脱落/饱和样本不参与峰值判定，但计时继续推进（超时判无效）。 */
    if ((s->flags & (ECG_SAMPLE_FLAG_LEAD_OFF | ECG_SAMPLE_FLAG_SATURATED)) != 0u) {
        s_in_candidate = false;
        s_prev_integ = integ;
        return;
    }

    /* 学习期：只统计噪声/信号水平，不判定峰值，避免上电首样本误触发。 */
    if (!s_warmed) {
        if (integ > s_init_max) {
            s_init_max = integ;
        }
        s_npki += (integ - s_npki) / 2;
        if (s_n >= HR_WARMUP_SAMPLES) {
            s_warmed = true;
            s_spki = s_init_max;
        }
        s_prev_integ = integ;
        return;
    }

    threshold = s_npki + (s_spki - s_npki) / 4;

    /* 峰值精修窗：跟踪窗内积分最大值作为 R 波位置。 */
    if (s_in_candidate) {
        if (integ > s_cand_max) {
            s_cand_max = integ;
            s_cand_pos = (s_n > 0u) ? (s_n - 1u) : 0u;
        }
        if (s_cand_left > 0u) {
            --s_cand_left;
        }
        if (s_cand_left == 0u) {
            finish_candidate();
        }
        s_prev_integ = integ;
        return;
    }

    if ((integ > threshold) && (s_prev_integ <= threshold)) {
        /* 上升沿且满足不应期才开启候选峰。 */
        if (!s_have_peak ||
            ((s_n - 1u - s_last_peak_pos) >= HR_REFRACTORY_SAMPLES)) {
            s_in_candidate = true;
            s_cand_max = integ;
            s_cand_pos = (s_n > 0u) ? (s_n - 1u) : 0u;
            s_cand_left = HR_PEAK_SEARCH_SAMPLES;
        } else {
            s_npki += (integ - s_npki) / 2;
        }
    } else {
        s_npki += (integ - s_npki) / 2;
    }

    s_prev_integ = integ;
}

bool hr_detector_get(uint16_t *hr_x10, uint16_t *rr_ms, bool *valid)
{
    bool is_valid;

    /* 5 s 无有效 R 波即判无效，不允许沿用旧心率。 */
    is_valid = s_have_peak &&
               (s_n > 0u) &&
               ((s_n - s_last_peak_pos) <= HR_DETECTOR_TIMEOUT_SAMPLES) &&
               (s_rr_count >= 3u);

    if (hr_x10 != 0) {
        *hr_x10 = is_valid ? s_hr_x10 : ECG_HR_INVALID;
    }
    if (rr_ms != 0) {
        *rr_ms = is_valid ? s_rr_ms : 0u;
    }
    if (valid != 0) {
        *valid = is_valid;
    }
    return is_valid;
}