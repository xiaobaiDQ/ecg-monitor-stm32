/**
 * @file    SDCard.c
 * @brief   microSD 卡 SPI 模式驱动实现（STM32F10x StdPeriph，SPI2）。
 *
 * 参考 SD 卡物理层简化规范（SPI 模式）：CMD0 → CMD8 → ACMD41 → CMD58 →
 * CMD9(CSD)。所有等待均有超时上限，失败返回错误码，不阻塞主循环。
 */
#include "stm32f10x.h"
#include "SDCard.h"
#include "board_config.h"

#define SD_CS_PIN               ((uint16_t)(1u << BOARD_SD_CS_PIN))
#define SD_SCK_PIN              ((uint16_t)(1u << BOARD_SD_SCK_PIN))
#define SD_MISO_PIN             ((uint16_t)(1u << BOARD_SD_MISO_PIN))
#define SD_MOSI_PIN             ((uint16_t)(1u << BOARD_SD_MOSI_PIN))

#define SD_CS_LOW()             GPIO_ResetBits(GPIOB, SD_CS_PIN)
#define SD_CS_HIGH()            GPIO_SetBits(GPIOB, SD_CS_PIN)

#define SD_DUMMY_BYTE           0xFFu
#define SD_TOKEN_START_BLOCK    0xFEu
#define SD_TOKEN_DATA_ACCEPTED  0x05u

#define SD_CMD_TIMEOUT          0x0000FFFFu  /* R1 轮询上限 */
#define SD_READ_TIMEOUT         0x001FFFFFu  /* 数据令牌等待上限 */
#define SD_BUSY_TIMEOUT         0x00FFFFFFu  /* 写忙等待上限 */
#define SD_INIT_RETRY           2000u        /* ACMD41 重试次数（约数百 ms） */

/*
 * CMD0 的 CRC 0x95 与 CMD8 的 CRC 0x87 在 SPI 模式下必须正确；
 * 其余命令 CRC 被卡忽略，统一填 0x01。
 */
#define SD_CMD0_CRC             0x95u
#define SD_CMD8_CRC             0x87u
#define SD_DEFAULT_CRC          0x01u

static sd_card_info_t s_card;
static uint8_t s_ready;

static uint8_t SD_SPI_TxRx(uint8_t tx);
static uint8_t SD_SendCmd(uint8_t cmd, uint32_t arg, uint8_t crc);
static uint8_t SD_WaitToken(uint8_t token);
static void SD_SetSpeed(uint16_t prescaler);
static void SD_Select(void);
static void SD_Deselect(void);
static uint32_t SD_ParseCapacity(const uint8_t csd[16], uint8_t *version);

/**
  * @brief  全双工收发一个字节（SPI2 主机，带超时）。
  */
static uint8_t SD_SPI_TxRx(uint8_t tx)
{
	uint32_t timeout;

	timeout = SD_CMD_TIMEOUT;
	while (SPI_I2S_GetFlagStatus(SPI2, SPI_I2S_FLAG_TXE) == RESET)
	{
		if (--timeout == 0u)
		{
			return SD_DUMMY_BYTE;
		}
	}
	SPI_I2S_SendData(SPI2, tx);

	timeout = SD_CMD_TIMEOUT;
	while (SPI_I2S_GetFlagStatus(SPI2, SPI_I2S_FLAG_RXNE) == RESET)
	{
		if (--timeout == 0u)
		{
			return SD_DUMMY_BYTE;
		}
	}
	return (uint8_t)SPI_I2S_ReceiveData(SPI2);
}

/**
  * @brief  发送 6 字节命令并返回 R1（0xFF 表示无响应/超时）。
  * @note   调用方负责 CS 拉低/拉高。
  */
static uint8_t SD_SendCmd(uint8_t cmd, uint32_t arg, uint8_t crc)
{
	uint32_t timeout;
	uint8_t r1;

	(void)SD_SPI_TxRx(SD_DUMMY_BYTE);			/* 命令前的 8 个时钟 */

	(void)SD_SPI_TxRx((uint8_t)(0x40u | cmd));
	(void)SD_SPI_TxRx((uint8_t)(arg >> 24));
	(void)SD_SPI_TxRx((uint8_t)(arg >> 16));
	(void)SD_SPI_TxRx((uint8_t)(arg >> 8));
	(void)SD_SPI_TxRx((uint8_t)arg);
	(void)SD_SPI_TxRx(crc);

	timeout = SD_CMD_TIMEOUT;
	do
	{
		r1 = SD_SPI_TxRx(SD_DUMMY_BYTE);
		if (--timeout == 0u)
		{
			return SD_DUMMY_BYTE;
		}
	} while ((r1 & 0x80u) != 0u);

	return r1;
}

/**
  * @brief  等待数据令牌。
  */
static uint8_t SD_WaitToken(uint8_t token)
{
	uint32_t timeout = SD_READ_TIMEOUT;
	uint8_t value;

	do
	{
		value = SD_SPI_TxRx(SD_DUMMY_BYTE);
		if (--timeout == 0u)
		{
			return 0u;
		}
	} while (value != token);

	return 1u;
}

/**
  * @brief  切换 SPI2 速率（先关外设再改分频）。
  */
static void SD_SetSpeed(uint16_t prescaler)
{
	SPI_Cmd(SPI2, DISABLE);
	SPI2->CR1 = (uint16_t)((SPI2->CR1 & (uint16_t)~SPI_BaudRatePrescaler_256) | prescaler);
	SPI_Cmd(SPI2, ENABLE);
}

/**
  * @brief  CS 拉低并丢弃一个字节。
  */
static void SD_Select(void)
{
	SD_CS_LOW();
	(void)SD_SPI_TxRx(SD_DUMMY_BYTE);
}

/**
  * @brief  CS 拉高并补 8 个时钟释放总线。
  */
static void SD_Deselect(void)
{
	SD_CS_HIGH();
	(void)SD_SPI_TxRx(SD_DUMMY_BYTE);
}

/**
  * @brief  由 CSD 解析容量（512 B 块数）。
  * @param  csd     16 字节 CSD
  * @param  version 输出 CSD 结构版本（0 或 1）
  */
static uint32_t SD_ParseCapacity(const uint8_t csd[16], uint8_t *version)
{
	uint8_t csd_version;
	uint32_t c_size;
	uint32_t blocks;

	csd_version = (uint8_t)((csd[0] >> 6) & 0x03u);
	*version = csd_version;

	if (csd_version == 1u)
	{
		/* CSD v2.0：c_size 单位 512 KB，容量 = (c_size+1) * 512 KB */
		c_size = ((uint32_t)(csd[7] & 0x3Fu) << 16) |
		         ((uint32_t)csd[8] << 8) |
		         (uint32_t)csd[9];
		blocks = (c_size + 1u) * 1024u;
	}
	else if (csd_version == 0u)
	{
		uint8_t c_size_mult;
		uint8_t read_bl_len;
		int8_t exponent;

		c_size = ((uint32_t)(csd[6] & 0x03u) << 10) |
		         ((uint32_t)csd[7] << 2) |
		         ((uint32_t)(csd[8] >> 6) & 0x03u);
		c_size_mult = (uint8_t)(((csd[9] & 0x03u) << 1) | ((csd[10] >> 7) & 0x01u));
		read_bl_len = (uint8_t)(csd[5] & 0x0Fu);

		/* blocks = (c_size+1) * 2^(c_size_mult+2) * 2^read_bl_len / 512 */
		exponent = (int8_t)((int8_t)c_size_mult + 2 + (int8_t)read_bl_len - 9);
		if (exponent >= 0)
		{
			blocks = (c_size + 1u) << (uint8_t)exponent;
		}
		else
		{
			blocks = (c_size + 1u) >> (uint8_t)(-exponent);
		}
	}
	else
	{
		blocks = 0u;
	}

	return blocks;
}

/**
  * @brief  初始化 SPI2 与 SD 卡。
  */
sd_status_t SD_Init(void)
{
	GPIO_InitTypeDef GPIO_InitStructure;
	SPI_InitTypeDef SPI_InitStructure;
	uint8_t r1;
	uint8_t r7[4];
	uint8_t csd[16];
	uint8_t ocr[4];
	uint8_t i;
	uint16_t retry;
	uint32_t ocr_value;

	s_ready = 0u;
	s_card.type = SD_TYPE_UNKNOWN;
	s_card.csd_version = 0u;
	s_card.rca = 0u;
	s_card.block_count = 0u;
	s_card.block_size = (uint16_t)SD_BLOCK_SIZE;

	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);
	RCC_APB1PeriphClockCmd(RCC_APB1Periph_SPI2, ENABLE);

	/* CS 推挽输出，默认高 */
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_InitStructure.GPIO_Pin = SD_CS_PIN;
	GPIO_Init(GPIOB, &GPIO_InitStructure);
	SD_CS_HIGH();

	/* SCK/MOSI 复用推挽，MISO 浮空输入 */
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
	GPIO_InitStructure.GPIO_Pin = SD_SCK_PIN | SD_MOSI_PIN;
	GPIO_Init(GPIOB, &GPIO_InitStructure);

	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN_FLOATING;
	GPIO_InitStructure.GPIO_Pin = SD_MISO_PIN;
	GPIO_Init(GPIOB, &GPIO_InitStructure);

	/* 初始化阶段 ≤400 kHz：36 MHz / 128 = 281.25 kHz */
	SPI_InitStructure.SPI_Direction = SPI_Direction_2Lines_FullDuplex;
	SPI_InitStructure.SPI_Mode = SPI_Mode_Master;
	SPI_InitStructure.SPI_DataSize = SPI_DataSize_8b;
	SPI_InitStructure.SPI_CPOL = SPI_CPOL_Low;
	SPI_InitStructure.SPI_CPHA = SPI_CPHA_1Edge;
	SPI_InitStructure.SPI_NSS = SPI_NSS_Soft;
	SPI_InitStructure.SPI_BaudRatePrescaler = SPI_BaudRatePrescaler_128;
	SPI_InitStructure.SPI_FirstBit = SPI_FirstBit_MSB;
	SPI_InitStructure.SPI_CRCPolynomial = 7u;
	SPI_Init(SPI2, &SPI_InitStructure);
	SPI_Cmd(SPI2, ENABLE);

	/* 上电至少 74 个时钟：CS 高时发 10 个 0xFF */
	SD_CS_HIGH();
	for (i = 0u; i < 10u; i++)
	{
		(void)SD_SPI_TxRx(SD_DUMMY_BYTE);
	}

	/* CMD0：进入 SPI 模式 */
	SD_Select();
	r1 = SD_SendCmd(0u, 0u, SD_CMD0_CRC);
	SD_Deselect();
	if (r1 != 0x01u)
	{
		return SD_ERR_NO_CARD;
	}

	/* CMD8：接口条件（2.7~3.6 V，校验 0x1AA） */
	SD_Select();
	r1 = SD_SendCmd(8u, 0x000001AAu, SD_CMD8_CRC);
	if (r1 == 0x01u)
	{
		for (i = 0u; i < 4u; i++)
		{
			r7[i] = SD_SPI_TxRx(SD_DUMMY_BYTE);
		}
		if ((r7[2] != 0x01u) || (r7[3] != 0xAAu))
		{
			SD_Deselect();
			return SD_ERR_RESPONSE;
		}
	}
	SD_Deselect();

	/* ACMD41：等待卡退出空闲 */
	retry = SD_INIT_RETRY;
	do
	{
		SD_Select();
		r1 = SD_SendCmd(55u, 0u, SD_DEFAULT_CRC);
		SD_Deselect();
		if (r1 > 0x01u)
		{
			return SD_ERR_RESPONSE;
		}

		SD_Select();
		r1 = SD_SendCmd(41u, 0x40000000u, SD_DEFAULT_CRC);
		SD_Deselect();
		if (retry-- == 0u)
		{
			return SD_ERR_TIMEOUT;
		}
	} while (r1 != 0x00u);

	/* CMD58：读 OCR，判断 CCS（块寻址） */
	SD_Select();
	r1 = SD_SendCmd(58u, 0u, SD_DEFAULT_CRC);
	if (r1 != 0x00u)
	{
		SD_Deselect();
		return SD_ERR_RESPONSE;
	}
	for (i = 0u; i < 4u; i++)
	{
		ocr[i] = SD_SPI_TxRx(SD_DUMMY_BYTE);
	}
	SD_Deselect();

	ocr_value = ((uint32_t)ocr[0] << 24) | ((uint32_t)ocr[1] << 16) |
	            ((uint32_t)ocr[2] << 8) | (uint32_t)ocr[3];

	if ((ocr_value & 0x40000000u) != 0u)
	{
		s_card.type = SD_TYPE_SDHC;
	}
	else
	{
		s_card.type = SD_TYPE_SDSC;
		/* 标准容量卡需要显式设置 512 B 块长 */
		SD_Select();
		r1 = SD_SendCmd(16u, SD_BLOCK_SIZE, SD_DEFAULT_CRC);
		SD_Deselect();
		if (r1 != 0x00u)
		{
			return SD_ERR_RESPONSE;
		}
	}

	/* CMD9：读 CSD 解析容量 */
	SD_Select();
	r1 = SD_SendCmd(9u, 0u, SD_DEFAULT_CRC);
	if (r1 != 0x00u)
	{
		SD_Deselect();
		return SD_ERR_RESPONSE;
	}
	if (!SD_WaitToken(SD_TOKEN_START_BLOCK))
	{
		SD_Deselect();
		return SD_ERR_TIMEOUT;
	}
	for (i = 0u; i < 16u; i++)
	{
		csd[i] = SD_SPI_TxRx(SD_DUMMY_BYTE);
	}
	(void)SD_SPI_TxRx(SD_DUMMY_BYTE);		/* CRC16 高字节 */
	(void)SD_SPI_TxRx(SD_DUMMY_BYTE);		/* CRC16 低字节 */
	SD_Deselect();

	s_card.block_count = SD_ParseCapacity(csd, &s_card.csd_version);

	/* 识别完成，提速到 18 MHz（36 MHz / 2） */
	SD_SetSpeed(SPI_BaudRatePrescaler_2);

	s_ready = 1u;
	return SD_OK;
}

/**
  * @brief  读一个 512 B 块。
  */
sd_status_t SD_ReadBlock(uint32_t block, uint8_t *buf)
{
	uint32_t arg;
	uint16_t i;
	uint8_t r1;

	if ((buf == 0) || (s_ready == 0u))
	{
		return SD_ERR_ARG;
	}

	arg = (s_card.type == SD_TYPE_SDHC) ? block : (block * (uint32_t)SD_BLOCK_SIZE);

	SD_Select();
	r1 = SD_SendCmd(17u, arg, SD_DEFAULT_CRC);
	if (r1 != 0x00u)
	{
		SD_Deselect();
		return SD_ERR_RESPONSE;
	}
	if (!SD_WaitToken(SD_TOKEN_START_BLOCK))
	{
		SD_Deselect();
		return SD_ERR_TIMEOUT;
	}

	for (i = 0u; i < (uint16_t)SD_BLOCK_SIZE; i++)
	{
		buf[i] = SD_SPI_TxRx(SD_DUMMY_BYTE);
	}
	(void)SD_SPI_TxRx(SD_DUMMY_BYTE);		/* CRC16 高字节 */
	(void)SD_SPI_TxRx(SD_DUMMY_BYTE);		/* CRC16 低字节 */
	SD_Deselect();

	return SD_OK;
}

/**
  * @brief  写一个 512 B 块。
  */
sd_status_t SD_WriteBlock(uint32_t block, const uint8_t *buf)
{
	uint32_t arg;
	uint32_t timeout;
	uint16_t i;
	uint8_t r1;
	uint8_t response;

	if ((buf == 0) || (s_ready == 0u))
	{
		return SD_ERR_ARG;
	}

	arg = (s_card.type == SD_TYPE_SDHC) ? block : (block * (uint32_t)SD_BLOCK_SIZE);

	SD_Select();
	r1 = SD_SendCmd(24u, arg, SD_DEFAULT_CRC);
	if (r1 != 0x00u)
	{
		SD_Deselect();
		return SD_ERR_RESPONSE;
	}

	(void)SD_SPI_TxRx(SD_TOKEN_START_BLOCK);
	for (i = 0u; i < (uint16_t)SD_BLOCK_SIZE; i++)
	{
		(void)SD_SPI_TxRx(buf[i]);
	}
	(void)SD_SPI_TxRx(SD_DUMMY_BYTE);		/* CRC16 占位：SPI 模式可关闭校验 */
	(void)SD_SPI_TxRx(SD_DUMMY_BYTE);

	response = SD_SPI_TxRx(SD_DUMMY_BYTE);
	if ((response & 0x1Fu) != SD_TOKEN_DATA_ACCEPTED)
	{
		SD_Deselect();
		return SD_ERR_WRITE;
	}

	/* 等待卡内部写完成（DO 从 0 变 1） */
	timeout = SD_BUSY_TIMEOUT;
	while (SD_SPI_TxRx(SD_DUMMY_BYTE) == 0x00u)
	{
		if (--timeout == 0u)
		{
			SD_Deselect();
			return SD_ERR_TIMEOUT;
		}
	}
	SD_Deselect();

	return SD_OK;
}

/**
  * @brief  取缓存的卡信息。
  */
sd_status_t SD_GetCardInfo(sd_card_info_t *info)
{
	if (info == 0)
	{
		return SD_ERR_ARG;
	}
	if (s_ready == 0u)
	{
		return SD_ERR_NO_CARD;
	}

	*info = s_card;
	return SD_OK;
}

/**
  * @brief  是否已成功初始化。
  */
uint8_t SD_IsReady(void)
{
	return s_ready;
}