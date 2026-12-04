/**
 * @file    SDCard.h
 * @brief   microSD 卡 SPI 模式驱动（SPI2：CS=PB12, SCK=PB13, MISO=PB14, MOSI=PB15）。
 *
 * 初始化阶段 SPI2 ≤400 kHz，识别成功后提升到 18 MHz。当前仅提供扇区级
 * 块读写；FatFs 文件系统挂载留到后续里程碑（TODO）。
 * 卡座无卡检测脚：SD_Init 失败即按“无卡/不兼容卡”处理。
 */
#ifndef SDCARD_H
#define SDCARD_H

#include <stdint.h>

#define SD_BLOCK_SIZE   512u

typedef enum {
    SD_OK = 0,
    SD_ERR_ARG,
    SD_ERR_NO_CARD,
    SD_ERR_TIMEOUT,
    SD_ERR_RESPONSE,
    SD_ERR_WRITE
} sd_status_t;

typedef enum {
    SD_TYPE_UNKNOWN = 0,
    SD_TYPE_SDSC,       /* 标准容量卡，按字节寻址 */
    SD_TYPE_SDHC        /* 高容量/扩展容量卡，按块寻址 */
} sd_type_t;

typedef struct {
    sd_type_t type;
    uint8_t   csd_version;      /* 0 = CSD v1.0，1 = CSD v2.0 */
    uint16_t  rca;              /* 相对卡地址 */
    uint32_t  block_count;      /* 512 B 块总数；0 表示解析失败 */
    uint16_t  block_size;       /* 固定 512 */
} sd_card_info_t;

/**
 * @brief  初始化 SPI2 并完成卡识别（CMD0/CMD8/ACMD41/CMD58/CMD9）。
 * @retval SD_OK 成功；SD_ERR_NO_CARD 无响应或初始化超时。
 */
sd_status_t SD_Init(void);

/** 读一个 512 B 块（block 为块地址，内部按卡类型换算）。 */
sd_status_t SD_ReadBlock(uint32_t block, uint8_t *buf);

/** 写一个 512 B 块。 */
sd_status_t SD_WriteBlock(uint32_t block, const uint8_t *buf);

/** 取缓存的卡信息（需先 SD_Init 成功）。 */
sd_status_t SD_GetCardInfo(sd_card_info_t *info);

/** 是否已成功初始化。 */
uint8_t SD_IsReady(void);

#endif /* SDCARD_H */