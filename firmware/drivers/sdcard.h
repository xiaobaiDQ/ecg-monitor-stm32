/**
 * @file    sdcard.h
 * @brief   microSD（SPI2 + FatFs）接口。
 *
 * FatFs 源码不随本骨架提供（见 firmware/README.md 的 Keil 接入说明）；
 * 本文件只定义记录层需要的挂载与顺序写接口。
 */
#ifndef SDCARD_H
#define SDCARD_H

#include <stdint.h>
#include <stdbool.h>

/** 挂载 FAT32 卡；无卡返回 false（上层显示 NO SD，采集继续）。 */
bool sdcard_mount(void);

/** 打开/创建记录文件（8.3 短文件名，如 "ECG0001.ECG"）。 */
bool sdcard_open_write(const char *filename);

/** 顺序写入；失败返回 false（上层重试 3 次后停录）。 */
bool sdcard_write(const uint8_t *data, uint32_t len);

/** f_sync：保证已写块落盘。 */
bool sdcard_sync(void);

void sdcard_close(void);

/**
 * @brief 适配 record_store 的写回调（ctx 未使用）。
 * @note 桩实现返回 false，避免未挂载时静默丢数据。
 */
bool sdcard_record_write(void *ctx, const uint8_t *data, uint32_t len);

#endif /* SDCARD_H */