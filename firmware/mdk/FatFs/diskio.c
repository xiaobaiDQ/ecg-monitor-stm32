/**
 * @file    diskio.c
 * @brief   FatFs R0.11 底层磁盘接口，直接对接本项目的 SDCard SPI 驱动。
 *
 * 只实现单卷（pdrv = 0）。所有块操作最终进入 SDCard.c 的
 * SD_ReadBlock / SD_WriteBlock，那里每次 SPI 收发、R1 轮询、数据令牌和
 * 写忙等待都有有限超时；本层不引入无限等待。
 */
#include "diskio.h"
#include "SDCard.h"

#if (SD_BLOCK_SIZE != 512u)
#error "FatFs expects a 512-byte sector"
#endif

DSTATUS disk_status(BYTE pdrv)
{
    if (pdrv != 0u) {
        return STA_NOINIT;
    }
    return (SD_IsReady() != 0u) ? 0u : STA_NOINIT;
}

DSTATUS disk_initialize(BYTE pdrv)
{
    if (pdrv != 0u) {
        return STA_NOINIT;
    }
    return (SD_Init() == SD_OK) ? 0u : STA_NOINIT;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, DWORD sector, UINT count)
{
    UINT i;

    if ((pdrv != 0u) || (buff == 0) || (count == 0u)) {
        return RES_PARERR;
    }
    if (SD_IsReady() == 0u) {
        return RES_NOTRDY;
    }

    for (i = 0u; i < count; ++i) {
        uint8_t *dst = &buff[(uint32_t)i * SD_BLOCK_SIZE];

        if (SD_ReadBlock((uint32_t)sector + i, dst) != SD_OK) {
            return RES_ERROR;
        }
    }
    return RES_OK;
}

#if _USE_WRITE == 1
DRESULT disk_write(BYTE pdrv, const BYTE *buff, DWORD sector, UINT count)
{
    UINT i;

    if ((pdrv != 0u) || (buff == 0) || (count == 0u)) {
        return RES_PARERR;
    }
    if (SD_IsReady() == 0u) {
        return RES_NOTRDY;
    }

    for (i = 0u; i < count; ++i) {
        const uint8_t *src = &buff[(uint32_t)i * SD_BLOCK_SIZE];

        if (SD_WriteBlock((uint32_t)sector + i, src) != SD_OK) {
            return RES_ERROR;
        }
    }
    return RES_OK;
}
#endif /* _USE_WRITE == 1 */

#if _USE_IOCTL == 1
DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
    sd_card_info_t info;

    if (pdrv != 0u) {
        return RES_PARERR;
    }

    switch (cmd) {
    case CTRL_SYNC:
        /* SD_WriteBlock 内部已等待卡忙结束，写操作是同步的。 */
        return RES_OK;

    case GET_SECTOR_COUNT:
        if ((buff == 0) || (SD_GetCardInfo(&info) != SD_OK)) {
            return RES_PARERR;
        }
        *(DWORD *)buff = (DWORD)info.block_count;
        return RES_OK;

    case GET_SECTOR_SIZE:
        if (buff == 0) {
            return RES_PARERR;
        }
        *(WORD *)buff = (WORD)SD_BLOCK_SIZE;
        return RES_OK;

    case GET_BLOCK_SIZE:
        if (buff == 0) {
            return RES_PARERR;
        }
        /* 卡内擦除块大小未知；FatFs 只在格式化时用，填 1 表示按扇区。 */
        *(DWORD *)buff = 1u;
        return RES_OK;

    default:
        return RES_PARERR;
    }
}
#endif /* _USE_IOCTL == 1 */