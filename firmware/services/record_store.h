/**
 * @file    record_store.h
 * @brief   SD 记录组装：64 B 文件头（ECG1）+ 512 B 数据块（EB01，160 样本）。
 *
 * 纯 C99 / 零硬件依赖 / 零动态内存。底层 FatFs 写入通过回调注入，
 * 主机端可直接用内存缓冲验证字节布局与 CRC（V2 第 6.4 / 7.4 节）。
 */
#ifndef RECORD_STORE_H
#define RECORD_STORE_H

#include <stdint.h>
#include <stdbool.h>
#include "ecg_types.h"

#define RECORD_STORE_HEADER_BYTES   64u
#define RECORD_STORE_BLOCK_BYTES    512u
#define RECORD_STORE_BLOCK_SAMPLES  160u
#define RECORD_STORE_SAMPLE_BYTES   3u
#define RECORD_STORE_SAMPLE_OFFSET  28u
#define RECORD_STORE_CRC_OFFSET     508u

/** 文件名 "ECG0001.ECG" 的字节数（含结尾 '\0'）。 */
#define RECORD_STORE_NAME_BYTES     12u
/** 文件名编号范围：ECG0001.ECG ~ ECG9999.ECG。 */
#define RECORD_STORE_NAME_MIN       1u
#define RECORD_STORE_NAME_MAX       9999u

/** 底层写回调：完整写入 len 字节返回 true；ctx 由上层提供。 */
typedef bool (*record_store_write_fn)(void *ctx, const uint8_t *data, uint32_t len);

/** 文件名占用检查结果。ERROR 表示读卡失败，调用方应立即中止扫描。 */
typedef enum {
    RECORD_STORE_NAME_ERROR = -1,   /* 读写错误（卡掉线、卷失效等） */
    RECORD_STORE_NAME_FREE  = 0,    /* 不存在，可使用 */
    RECORD_STORE_NAME_TAKEN = 1     /* 已存在 */
} record_store_name_status_t;

/** 文件名是否已被占用；返回 ERROR 表示 I/O 失败，扫描必须立即停止。 */
typedef record_store_name_status_t (*record_store_name_exists_fn)(void *ctx, const char *name);

/**
 * @brief 生成指定编号的文件名（8.3 大写）。
 * @param number 1..9999
 * @param out    输出缓冲，至少 RECORD_STORE_NAME_BYTES 字节
 * @return false 编号越界、缓冲为空或太小。
 */
bool record_store_format_name(uint32_t number, char *out, uint32_t out_size);

/**
 * @brief 从 ECG0001.ECG 起寻找第一个未被占用的编号。
 * @param exists     判断文件是否存在的回调（不可为空）
 * @param out        输出文件名，至少 RECORD_STORE_NAME_BYTES 字节
 * @param number_out 输出编号（可为 NULL）
 * @return false 编号用尽、扫描遇到读写错误或参数非法。
 * @note  回调返回 RECORD_STORE_NAME_ERROR 时立即返回 false，不再继续试后续编号。
 */
bool record_store_pick_filename(record_store_name_exists_fn exists, void *ctx,
                                char *out, uint32_t out_size,
                                uint32_t *number_out);

/**
 * @brief 由“已挂载 / 写失败”解析存储卡状态。
 * @note  写失败优先：卡还在但写超时或卡满时必须报 SD_ERROR，而不是 SD_NO_CARD。
 */
sd_state_t record_store_sd_state(bool mounted, bool write_error);

/**
 * @brief 绑定写入通道；写入函数为空返回 false。
 * @note 可重复调用以更换介质，但会清空当前块状态。
 */
bool record_store_init(record_store_write_fn write_fn, void *ctx);

/**
 * @brief 开始记录：生成并写出 64 B 文件头，块序号归零。
 * @param start_uptime_ms 开始记录时的系统运行毫秒数（写入文件头）。
 */
bool record_store_start(uint32_t start_uptime_ms);

/** 设置后续数据块使用的起始心率与流级 flags（主循环在喂样本前更新）。 */
void record_store_set_context(uint16_t hr_x10, uint16_t flags);

/**
 * @brief 送入一个样本；每满 160 样本组装并写出一个 512 B 块。
 * @return false 表示未在记录、写失败或参数非法。
 */
bool record_store_feed(const ecg_sample_t *s);

/** 停止记录：写出未满的尾块（补 0）并结束。 */
bool record_store_stop(void);

/** 是否处于记录状态（写失败后自动转为 false）。 */
bool record_store_active(void);

/** 是否发生过写入失败。 */
bool record_store_has_error(void);

/** 已写出的完整块数（不含文件头与尾块）。 */
uint32_t record_store_block_count(void);

#endif /* RECORD_STORE_H */