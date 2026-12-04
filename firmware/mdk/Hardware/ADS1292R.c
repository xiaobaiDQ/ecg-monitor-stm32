/**
 * @file    ADS1292R.c
 * @brief   ADS1292R 驱动实现（STM32F10x StdPeriph，SPI1 模式 1，2.25 MHz）。
 *
 * 约束：不臆造寄存器位值。命令码与寄存器地址按 TI SBAS502 命令集编写，
 * 具体配置值一律以 0x00 + TODO 占位，待手册复核后替换。
 */
#include "stm32f10x.h"
#include "ADS1292R.h"
#include "board_config.h"
#include "Delay.h"

/* ------------------------------------------------------------------------- */
/* 引脚（编号来自 board_config.h，端口按硬件真相源固定为 GPIOA / GPIOB）     */
/* ------------------------------------------------------------------------- */
#define ADS_CS_PIN          ((uint16_t)(1u << BOARD_ADS1292R_CS_PIN))
#define ADS_SCK_PIN         ((uint16_t)(1u << BOARD_ADS1292R_SCK_PIN))
#define ADS_MISO_PIN        ((uint16_t)(1u << BOARD_ADS1292R_MISO_PIN))
#define ADS_MOSI_PIN        ((uint16_t)(1u << BOARD_ADS1292R_MOSI_PIN))
#define ADS_DRDY_PIN        ((uint16_t)(1u << BOARD_ADS1292R_DRDY_PIN))
#define ADS_RESET_PIN       ((uint16_t)(1u << BOARD_ADS1292R_RESET_PIN))
#define ADS_START_PIN       ((uint16_t)(1u << BOARD_ADS1292R_START_PIN))

#define ADS_CS_LOW()        GPIO_ResetBits(GPIOA, ADS_CS_PIN)
#define ADS_CS_HIGH()       GPIO_SetBits(GPIOA, ADS_CS_PIN)
#define ADS_RESET_LOW()     GPIO_ResetBits(GPIOB, ADS_RESET_PIN)
#define ADS_RESET_HIGH()    GPIO_SetBits(GPIOB, ADS_RESET_PIN)
#define ADS_START_LOW()     GPIO_ResetBits(GPIOA, ADS_START_PIN)
#define ADS_START_HIGH()    GPIO_SetBits(GPIOA, ADS_START_PIN)

/* ------------------------------------------------------------------------- */
/* SPI 命令集与寄存器地址（TI SBAS502；本项目尚未对照原件逐条复核）         */
/* ------------------------------------------------------------------------- */
#define ADS_CMD_WAKEUP      0x02u
#define ADS_CMD_STANDBY     0x04u
#define ADS_CMD_RESET       0x06u
#define ADS_CMD_START       0x08u
#define ADS_CMD_STOP        0x0Au
#define ADS_CMD_RDATAC      0x10u
#define ADS_CMD_SDATAC      0x11u
#define ADS_CMD_RDATA       0x12u
#define ADS_CMD_RREG        0x20u
#define ADS_CMD_WREG        0x40u

#define ADS_REG_ID          0x00u
#define ADS_REG_CONFIG1     0x01u
#define ADS_REG_CONFIG2     0x02u
#define ADS_REG_LOFF        0x03u
#define ADS_REG_CH1SET      0x04u
#define ADS_REG_CH2SET      0x05u

/*
 * TODO(HW): 以下配置值待 TI SBAS502 手册复核（采样率 500 SPS、PGA 增益 6、
 * 内部 2.42 V 参考、CH2 关闭/短接、导联脱落电流档位）。复核前一律写 0x00，
 * 避免用臆造位值冒充“已配置”。
 */
#define ADS_CFG_CONFIG1     0x00u   /* TODO: 待 TI SBAS502 手册复核 */
#define ADS_CFG_CONFIG2     0x00u   /* TODO: 待 TI SBAS502 手册复核 */
#define ADS_CFG_CH1SET      0x00u   /* TODO: 待 TI SBAS502 手册复核 */
#define ADS_CFG_CH2SET      0x00u   /* TODO: 待 TI SBAS502 手册复核 */

#define ADS_SPI_TIMEOUT     0x0000FFFFu

static volatile uint8_t s_drdy_pending;

static uint8_t ADS_SPI_Transfer(uint8_t tx, uint8_t *rx);
static void ADS_SendCommand(uint8_t command);
static void ADS_GpioInit(void);
static void ADS_SpiInit(void);
static void ADS_ExtiInit(void);

/**
  * @brief  全双工收发一个字节，带超时。
  * @retval 1 成功；0 超时
  */
static uint8_t ADS_SPI_Transfer(uint8_t tx, uint8_t *rx)
{
	uint32_t timeout;

	timeout = ADS_SPI_TIMEOUT;
	while (SPI_I2S_GetFlagStatus(SPI1, SPI_I2S_FLAG_TXE) == RESET)
	{
		if (--timeout == 0u)
		{
			return 0u;
		}
	}
	SPI_I2S_SendData(SPI1, tx);

	timeout = ADS_SPI_TIMEOUT;
	while (SPI_I2S_GetFlagStatus(SPI1, SPI_I2S_FLAG_RXNE) == RESET)
	{
		if (--timeout == 0u)
		{
			return 0u;
		}
	}

	if (rx != 0)
	{
		*rx = (uint8_t)SPI_I2S_ReceiveData(SPI1);
	}
	else
	{
		(void)SPI_I2S_ReceiveData(SPI1);
	}
	return 1u;
}

/**
  * @brief  发送一条单字节命令（CS 包住）。
  */
static void ADS_SendCommand(uint8_t command)
{
	ADS_CS_LOW();
	(void)ADS_SPI_Transfer(command, 0);
	ADS_CS_HIGH();
	Delay_us(2u);			/* 满足 tSCCS（≥ 2 tCLK）后才能开始下一次访问 */
}


/**
  * @brief  GPIO 初始化：SPI1 复用脚、CS/RESET/START 输出、DRDY 上拉输入。
  */
static void ADS_GpioInit(void)
{
	GPIO_InitTypeDef GPIO_InitStructure;

	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB |
	                       RCC_APB2Periph_AFIO, ENABLE);

	/* SCK / MOSI：复用推挽 */
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_InitStructure.GPIO_Pin = ADS_SCK_PIN | ADS_MOSI_PIN;
	GPIO_Init(GPIOA, &GPIO_InitStructure);

	/* MISO：浮空输入 */
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN_FLOATING;
	GPIO_InitStructure.GPIO_Pin = ADS_MISO_PIN;
	GPIO_Init(GPIOA, &GPIO_InitStructure);

	/* DRDY：上拉输入（EXTI 下降沿） */
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;
	GPIO_InitStructure.GPIO_Pin = ADS_DRDY_PIN;
	GPIO_Init(GPIOA, &GPIO_InitStructure);

	/* CS / START：推挽输出，初始化后 CS 高、START 低 */
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
	GPIO_InitStructure.GPIO_Pin = ADS_CS_PIN | ADS_START_PIN;
	GPIO_Init(GPIOA, &GPIO_InitStructure);
	ADS_CS_HIGH();
	ADS_START_LOW();

	/* RESET：推挽输出，默认高（不复位） */
	GPIO_InitStructure.GPIO_Pin = ADS_RESET_PIN;
	GPIO_Init(GPIOB, &GPIO_InitStructure);
	ADS_RESET_HIGH();
}

/**
  * @brief  SPI1 初始化：主机、8 bit、MSB first、模式 1（CPOL=0, CPHA=1）、2.25 MHz。
  */
static void ADS_SpiInit(void)
{
	SPI_InitTypeDef SPI_InitStructure;

	RCC_APB2PeriphClockCmd(RCC_APB2Periph_SPI1, ENABLE);

	SPI_InitStructure.SPI_Direction = SPI_Direction_2Lines_FullDuplex;
	SPI_InitStructure.SPI_Mode = SPI_Mode_Master;
	SPI_InitStructure.SPI_DataSize = SPI_DataSize_8b;
	SPI_InitStructure.SPI_CPOL = SPI_CPOL_Low;
	SPI_InitStructure.SPI_CPHA = SPI_CPHA_2Edge;
	SPI_InitStructure.SPI_NSS = SPI_NSS_Soft;
	SPI_InitStructure.SPI_BaudRatePrescaler = SPI_BaudRatePrescaler_32;	/* 72 MHz / 32 = 2.25 MHz */
	SPI_InitStructure.SPI_FirstBit = SPI_FirstBit_MSB;
	SPI_InitStructure.SPI_CRCPolynomial = 7u;
	SPI_Init(SPI1, &SPI_InitStructure);

	SPI_Cmd(SPI1, ENABLE);
}

/**
  * @brief  DRDY 下降沿中断配置（EXTI1）。
  */
static void ADS_ExtiInit(void)
{
	EXTI_InitTypeDef EXTI_InitStructure;
	NVIC_InitTypeDef NVIC_InitStructure;

	GPIO_EXTILineConfig(GPIO_PortSourceGPIOA, (uint8_t)BOARD_ADS1292R_DRDY_PIN);

	EXTI_InitStructure.EXTI_Line = EXTI_Line1;
	EXTI_InitStructure.EXTI_Mode = EXTI_Mode_Interrupt;
	EXTI_InitStructure.EXTI_Trigger = EXTI_Trigger_Falling;
	EXTI_InitStructure.EXTI_LineCmd = ENABLE;
	EXTI_Init(&EXTI_InitStructure);

	NVIC_InitStructure.NVIC_IRQChannel = EXTI1_IRQn;
	NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 1u;
	NVIC_InitStructure.NVIC_IRQChannelSubPriority = 0u;
	NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
	NVIC_Init(&NVIC_InitStructure);
}

/**
  * @brief  初始化前端。
  */
ads1292r_status_t ADS1292R_Init(void)
{
	uint8_t id;

	ADS_GpioInit();
	ADS_SpiInit();
	ADS_ExtiInit();
	s_drdy_pending = 0u;

	/* 上电稳定 ≥10 ms 后做一次硬复位（RESET 低 ≥1 µs，再等待 ≥1 ms） */
	Delay_ms(10u);
	ADS_RESET_LOW();
	Delay_us(20u);
	ADS_RESET_HIGH();
	Delay_ms(2u);

	/* 停止连续读，允许寄存器访问 */
	ADS_SendCommand(ADS_CMD_SDATAC);
	Delay_us(10u);

	if (ADS1292R_WriteReg(ADS_REG_CONFIG1, ADS_CFG_CONFIG1) != ADS1292R_OK)
	{
		return ADS1292R_ERR_SPI;
	}
	if (ADS1292R_WriteReg(ADS_REG_CONFIG2, ADS_CFG_CONFIG2) != ADS1292R_OK)
	{
		return ADS1292R_ERR_SPI;
	}
	if (ADS1292R_WriteReg(ADS_REG_CH1SET, ADS_CFG_CH1SET) != ADS1292R_OK)
	{
		return ADS1292R_ERR_SPI;
	}
	if (ADS1292R_WriteReg(ADS_REG_CH2SET, ADS_CFG_CH2SET) != ADS1292R_OK)
	{
		return ADS1292R_ERR_SPI;
	}

	/* ID 仅作调试读取，期望值待手册复核，暂不据此判定失败 */
	id = ADS1292R_ReadId();
	(void)id;

	ADS_SendCommand(ADS_CMD_RDATAC);
	Delay_us(10u);
	ADS1292R_Start();

	return ADS1292R_OK;
}

/**
  * @brief  读单个寄存器。
  */
ads1292r_status_t ADS1292R_ReadReg(uint8_t reg, uint8_t *value)
{
	uint8_t dummy;
	uint8_t ok;

	if (value == 0)
	{
		return ADS1292R_ERR_ARG;
	}

	ADS_CS_LOW();
	ok = ADS_SPI_Transfer((uint8_t)(ADS_CMD_RREG | (reg & 0x1Fu)), &dummy);
	if (ok != 0u)
	{
		ok = ADS_SPI_Transfer(0x00u, &dummy);			/* 读 1 个寄存器：n-1 = 0 */
	}
	if (ok != 0u)
	{
		ok = ADS_SPI_Transfer(0x00u, value);
	}
	ADS_CS_HIGH();
	Delay_us(2u);

	return (ok != 0u) ? ADS1292R_OK : ADS1292R_ERR_TIMEOUT;
}

/**
  * @brief  写单个寄存器。
  */
ads1292r_status_t ADS1292R_WriteReg(uint8_t reg, uint8_t value)
{
	uint8_t dummy;
	uint8_t ok;

	ADS_CS_LOW();
	ok = ADS_SPI_Transfer((uint8_t)(ADS_CMD_WREG | (reg & 0x1Fu)), &dummy);
	if (ok != 0u)
	{
		ok = ADS_SPI_Transfer(0x00u, &dummy);			/* 写 1 个寄存器：n-1 = 0 */
	}
	if (ok != 0u)
	{
		ok = ADS_SPI_Transfer(value, &dummy);
	}
	ADS_CS_HIGH();
	Delay_us(2u);

	return (ok != 0u) ? ADS1292R_OK : ADS1292R_ERR_TIMEOUT;
}

/**
  * @brief  读取一帧 9 字节（RDATAC 模式，由 DRDY 触发）。
  */
ads1292r_status_t ADS1292R_ReadData(uint8_t raw[ADS1292R_DATA_FRAME_BYTES])
{
	uint8_t i;
	uint8_t ok = 1u;

	if (raw == 0)
	{
		return ADS1292R_ERR_ARG;
	}

	ADS_CS_LOW();
	for (i = 0u; (ok != 0u) && (i < ADS1292R_DATA_FRAME_BYTES); i++)
	{
		ok = ADS_SPI_Transfer(0x00u, &raw[i]);
	}
	ADS_CS_HIGH();

	return (ok != 0u) ? ADS1292R_OK : ADS1292R_ERR_TIMEOUT;
}

/**
  * @brief  START 引脚置高。
  */
void ADS1292R_Start(void)
{
	ADS_START_HIGH();
}

/**
  * @brief  START 引脚置低。
  */
void ADS1292R_Stop(void)
{
	ADS_START_LOW();
}

/**
  * @brief  读取 ID 寄存器（失败返回 0xFF）。
  */
uint8_t ADS1292R_ReadId(void)
{
	uint8_t id = 0xFFu;

	if (ADS1292R_ReadReg(ADS_REG_ID, &id) != ADS1292R_OK)
	{
		return 0xFFu;
	}
	return id;
}

/**
  * @brief  DRDY 下降沿中断：只置标志，采样搬运留给主循环。
  */
void ADS1292R_IsrDrdy(void)
{
	s_drdy_pending = 1u;
}

/**
  * @brief  读取并清除 DRDY 挂起标志。
  */
uint8_t ADS1292R_TakeDrdy(void)
{
	uint8_t pending;

	__disable_irq();
	pending = s_drdy_pending;
	s_drdy_pending = 0u;
	__enable_irq();

	return pending;
}