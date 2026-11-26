/**
 * @file    sdcard.c
 * @brief   microSD 驱动桩实现（FatFs 待接入）。
 */
#include "sdcard.h"

bool sdcard_mount(void)
{
    /* TODO(HW): SPI2 降至 ≤400 kHz → CMD0/CMD8/ACMD41/CMD58 → 升到 ≤18 MHz
       → f_mount。卡座无卡检测脚，只能以挂载结果判断。 */
    return false;
}

bool sdcard_open_write(const char *filename)
{
    (void)filename;
    /* TODO(HW): f_open(FA_CREATE_ALWAYS | FA_WRITE)，短文件名配置。 */
    return false;
}

bool sdcard_write(const uint8_t *data, uint32_t len)
{
    (void)data;
    (void)len;
    /* TODO(HW): f_write 并核对实际写入长度。 */
    return false;
}

bool sdcard_sync(void)
{
    /* TODO(HW): f_sync。 */
    return false;
}

void sdcard_close(void)
{
    /* TODO(HW): f_close。 */
}

bool sdcard_record_write(void *ctx, const uint8_t *data, uint32_t len)
{
    (void)ctx;
    return sdcard_write(data, len);
}