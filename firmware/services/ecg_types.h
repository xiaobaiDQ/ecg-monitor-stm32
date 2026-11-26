/**
 * @file    ecg_types.h
 * @brief   心电数据与系统状态的公共契约（对齐工程方案 V2 第 2.4 / 8.2 节）。
 *
 * 纯 C99：仅依赖 <stdint.h>/<stdbool.h>，无硬件依赖、无动态内存。
 */
#ifndef ECG_TYPES_H
#define ECG_TYPES_H

#include <stdint.h>
#include <stdbool.h>

/** 心率无效值（0.1 BPM），V2 第 2.4 / 7.2 节。 */
#define ECG_HR_INVALID              0xFFFFu

/** 单样本 flags（ecg_sample_t.flags），V2 第 2.4 节。 */
#define ECG_SAMPLE_FLAG_LEAD_OFF    0x01u   /* bit0 电极脱落 */
#define ECG_SAMPLE_FLAG_SATURATED   0x02u   /* bit1 输入饱和 */
#define ECG_SAMPLE_FLAG_RESERVED    0x04u   /* bit2 保留 */

/** 上行帧 / 记录块 flags，V2 第 7.1 节。 */
#define ECG_FLAG_LEAD_OFF           0x01u   /* bit0 电极脱落 */
#define ECG_FLAG_RECORDING          0x02u   /* bit1 正在记录 */
#define ECG_FLAG_ALARM_ACTIVE       0x04u   /* bit2 心率告警中 */
#define ECG_FLAG_ALARM_MUTED        0x08u   /* bit3 告警已静音 */
#define ECG_FLAG_SD_FAULT           0x10u   /* bit4 SD 异常（无卡/写失败/满） */
#define ECG_FLAG_DATA_OVERFLOW      0x20u   /* bit5 数据溢出 */
#define ECG_FLAG_RESERVED_MASK      0xC0u   /* bit6~7 保留，必须为 0 */

/** 采集样本：µV、全局序号、状态位。 */
typedef struct {
    int32_t  uv;        /* 微伏，已按 0.0481 µV/LSB 换算（整数运算） */
    uint32_t index;     /* 全局样本序号，从 0 递增 */
    uint8_t  flags;     /* ECG_SAMPLE_FLAG_* 位组合 */
} ecg_sample_t;

/** 设备状态快照（V2 第 2.4 节）。 */
typedef struct {
    uint16_t hr_x10;     /* 0.1 BPM；0xFFFF 表示无效 */
    uint32_t uptime_ms;  /* 上电后毫秒数 */
    uint32_t index;      /* 最新样本序号 */
    uint8_t  lead_off;   /* 0=正常，1=脱落 */
    uint8_t  recording;  /* 0/1 */
    uint8_t  alarm;      /* alarm_state_t 取值 */
    uint8_t  sd_state;   /* sd_state_t 取值 */
} ecg_status_t;

/** 系统状态（V2 第 8.2 节）。 */
typedef enum {
    SYS_INIT = 0,
    SYS_RUN,
    SYS_REC,
    SYS_FAULT
} sys_state_t;

/** 告警状态（V2 第 6.6 / 8.2 节）。 */
typedef enum {
    ALARM_NORMAL = 0,
    ALARM_HIGH,
    ALARM_LOW,
    ALARM_SILENCED
} alarm_state_t;

/** SD 状态（V2 第 8.2 节）。 */
typedef enum {
    SD_IDLE = 0,
    SD_RECORDING,
    SD_NO_CARD,
    SD_ERROR,
    SD_FULL
} sd_state_t;

#endif /* ECG_TYPES_H */