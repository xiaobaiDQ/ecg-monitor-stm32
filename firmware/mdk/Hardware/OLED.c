/**
 * @file    OLED.c
 * @brief   SSD1306 128x64 OLED 驱动，硬件 I2C1（PB6=SCL / PB7=SDA，400 kHz）。
 *
 * 引脚与总线参数以 docs/hardware/README.md 与 firmware/config/board_config.h 为准。
 * 文本 API 与底板工程保持一致；内部由软件 I2C 位操作改为 StdPeriph 硬件 I2C1，
 * 每个字节不再单独产生 START/STOP（按页/按字符突发写），避免清屏阻塞主循环过久。
 *
 * 所有总线等待均带轮询上限：超时后软件复位 I2C1 并放弃本次显示更新，绝不无限等待。
 */
#include "stm32f10x.h"
#include "OLED_Font.h"
#include "OLED.h"
#include "board_config.h"
#include "Delay.h"

#define OLED_I2C                I2C1
#define OLED_I2C_ADDR           ((uint8_t)(BOARD_OLED_I2C_ADDR_7BIT << 1))
#define OLED_I2C_TIMEOUT        0x0001FFFFu

#define OLED_CTRL_CMD           0x00u
#define OLED_CTRL_DATA          0x40u

static const uint8_t OLED_ZeroPage[BOARD_OLED_WIDTH] = { 0 };

static uint8_t OLED_I2C_WaitEvent(uint32_t event);
static void OLED_I2C_Recover(void);
static uint8_t OLED_I2C_Write(uint8_t control, const uint8_t *data, uint16_t len);
static void OLED_WriteCommand(uint8_t command);
static void OLED_SetCursor(uint8_t y, uint8_t x);

/**
  * @brief  硬件 I2C1 与 GPIO 初始化（PB6/PB7 复用开漏，400 kHz）。
  * @note   板上须有 SCL/SDA 上拉电阻；PB6/PB7 为 I2C1 默认引脚，无需重映射。
  */
static void OLED_I2C_GpioInit(void)
{
	GPIO_InitTypeDef GPIO_InitStructure;

	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);

	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_OD;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_InitStructure.GPIO_Pin = (uint16_t)(1u << BOARD_OLED_SCL_PIN) |
	                              (uint16_t)(1u << BOARD_OLED_SDA_PIN);
	GPIO_Init(GPIOB, &GPIO_InitStructure);
}

/**
  * @brief  I2C1 外设初始化。
  */
static void OLED_I2C_Init(void)
{
	I2C_InitTypeDef I2C_InitStructure;

	RCC_APB1PeriphClockCmd(RCC_APB1Periph_I2C1, ENABLE);

	OLED_I2C_GpioInit();

	I2C_InitStructure.I2C_Mode = I2C_Mode_I2C;
	I2C_InitStructure.I2C_DutyCycle = I2C_DutyCycle_2;
	I2C_InitStructure.I2C_OwnAddress1 = 0x00u;
	I2C_InitStructure.I2C_Ack = I2C_Ack_Enable;
	I2C_InitStructure.I2C_AcknowledgedAddress = I2C_AcknowledgedAddress_7bit;
	I2C_InitStructure.I2C_ClockSpeed = BOARD_OLED_I2C_HZ;
	I2C_Init(OLED_I2C, &I2C_InitStructure);

	I2C_Cmd(OLED_I2C, ENABLE);
}

/**
  * @brief  总线异常恢复：复位 I2C1 并重新初始化（调用方随后放弃本次事务）。
  */
static void OLED_I2C_Recover(void)
{
	I2C_GenerateSTOP(OLED_I2C, ENABLE);
	I2C_SoftwareResetCmd(OLED_I2C, ENABLE);
	I2C_SoftwareResetCmd(OLED_I2C, DISABLE);
	OLED_I2C_Init();
}

/**
  * @brief  等待指定的 I2C 事件，带超时。
  * @retval 1 事件到达；0 超时（总线已复位）。
  */
static uint8_t OLED_I2C_WaitEvent(uint32_t event)
{
	uint32_t timeout = OLED_I2C_TIMEOUT;

	while (I2C_CheckEvent(OLED_I2C, event) != SUCCESS)
	{
		if (--timeout == 0u)
		{
			OLED_I2C_Recover();
			return 0u;
		}
	}
	return 1u;
}

/**
  * @brief  一次完整 I2C 事务：START + 从机地址 + 控制字节 + 数据 + STOP。
  * @param  control 0x00 写命令 / 0x40 写数据
  * @retval 1 成功；0 失败（总线已尝试恢复）
  */
static uint8_t OLED_I2C_Write(uint8_t control, const uint8_t *data, uint16_t len)
{
	uint16_t i;
	uint8_t ok = 1u;

	if ((data == 0) || (len == 0u))
	{
		return 0u;
	}

	I2C_GenerateSTART(OLED_I2C, ENABLE);
	if (!OLED_I2C_WaitEvent(I2C_EVENT_MASTER_MODE_SELECT))
	{
		return 0u;
	}

	I2C_Send7bitAddress(OLED_I2C, OLED_I2C_ADDR, I2C_Direction_Transmitter);
	if (!OLED_I2C_WaitEvent(I2C_EVENT_MASTER_TRANSMITTER_MODE_SELECTED))
	{
		return 0u;
	}

	I2C_SendData(OLED_I2C, control);
	if (!OLED_I2C_WaitEvent(I2C_EVENT_MASTER_BYTE_TRANSMITTING))
	{
		ok = 0u;
	}

	for (i = 0u; (ok != 0u) && (i < len); i++)
	{
		I2C_SendData(OLED_I2C, data[i]);
		if (!OLED_I2C_WaitEvent(I2C_EVENT_MASTER_BYTE_TRANSMITTING))
		{
			ok = 0u;
		}
	}

	if (ok != 0u)
	{
		if (!OLED_I2C_WaitEvent(I2C_EVENT_MASTER_BYTE_TRANSMITTED))
		{
			ok = 0u;
		}
	}

	I2C_GenerateSTOP(OLED_I2C, ENABLE);
	return ok;
}

/**
  * @brief  OLED 写命令。
  */
static void OLED_WriteCommand(uint8_t command)
{
	(void)OLED_I2C_Write(OLED_CTRL_CMD, &command, 1u);
}

/**
  * @brief  OLED 设置光标位置（3 条命令合并为一次 I2C 事务）。
  * @param  y 页地址，范围：0~7
  * @param  x 列地址，范围：0~127
  */
static void OLED_SetCursor(uint8_t y, uint8_t x)
{
	uint8_t cmd[3];

	cmd[0] = (uint8_t)(0xB0u | (y & 0x07u));
	cmd[1] = (uint8_t)(0x10u | ((x & 0xF0u) >> 4));
	cmd[2] = (uint8_t)(0x00u | (x & 0x0Fu));
	(void)OLED_I2C_Write(OLED_CTRL_CMD, cmd, 3u);
}

/**
  * @brief  OLED 清屏（按页突发写 128 字节，8 次事务完成）。
  */
void OLED_Clear(void)
{
	uint8_t page;

	for (page = 0u; page < 8u; page++)
	{
		OLED_SetCursor(page, 0u);
		(void)OLED_I2C_Write(OLED_CTRL_DATA, OLED_ZeroPage, BOARD_OLED_WIDTH);
	}
}

/**
  * @brief  OLED 显示一个字符。
  * @param  Line 行位置，范围：1~4
  * @param  Column 列位置，范围：1~16
  * @param  Char 要显示的一个 ASCII 可见字符
  */
void OLED_ShowChar(uint8_t Line, uint8_t Column, char Char)
{
	if ((Line < 1u) || (Line > 4u) || (Column < 1u) || (Column > 16u))
	{
		return;
	}
	if ((Char < ' ') || (Char > '~'))
	{
		Char = ' ';
	}

	OLED_SetCursor((uint8_t)((Line - 1u) * 2u), (uint8_t)((Column - 1u) * 8u));
	(void)OLED_I2C_Write(OLED_CTRL_DATA, &OLED_F8x16[(uint8_t)Char - (uint8_t)' '][0], 8u);

	OLED_SetCursor((uint8_t)((Line - 1u) * 2u + 1u), (uint8_t)((Column - 1u) * 8u));
	(void)OLED_I2C_Write(OLED_CTRL_DATA, &OLED_F8x16[(uint8_t)Char - (uint8_t)' '][8], 8u);
}

/**
  * @brief  OLED 显示字符串。
  * @param  Line 起始行位置，范围：1~4
  * @param  Column 起始列位置，范围：1~16
  * @param  String 以 '\0' 结尾的字符串
  */
void OLED_ShowString(uint8_t Line, uint8_t Column, char *String)
{
	uint8_t i;

	if (String == 0)
	{
		return;
	}

	for (i = 0u; (String[i] != '\0') && ((Column + i) <= 16u); i++)
	{
		OLED_ShowChar(Line, (uint8_t)(Column + i), String[i]);
	}
}

/**
  * @brief  OLED 次方函数。
  */
uint32_t OLED_Pow(uint32_t X, uint32_t Y)
{
	uint32_t Result = 1u;

	while (Y-- != 0u)
	{
		Result *= X;
	}
	return Result;
}

/**
  * @brief  OLED 显示十进制无符号数字。
  * @param  Line 起始行位置，范围：1~4
  * @param  Column 起始列位置，范围：1~16
  * @param  Number 要显示的数字
  * @param  Length 显示长度，范围：1~10（超出末列自动截断）
  */
void OLED_ShowNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length)
{
	uint8_t i;

	for (i = 0u; i < Length; i++)
	{
		if ((Column + i) > 16u)
		{
			break;
		}
		OLED_ShowChar(Line, (uint8_t)(Column + i),
		              (char)(Number / OLED_Pow(10u, (uint32_t)(Length - i - 1u)) % 10u + (uint32_t)'0'));
	}
}

/**
  * @brief  OLED 显示十进制有符号数字。
  * @param  Line 起始行位置，范围：1~4
  * @param  Column 起始列位置，范围：1~16
  * @param  Number 要显示的数字
  * @param  Length 数字部分长度，范围：1~10
  */
void OLED_ShowSignedNum(uint8_t Line, uint8_t Column, int32_t Number, uint8_t Length)
{
	uint32_t magnitude;

	if (Number >= 0)
	{
		OLED_ShowChar(Line, Column, '+');
		magnitude = (uint32_t)Number;
	}
	else
	{
		OLED_ShowChar(Line, Column, '-');
		magnitude = (uint32_t)(-(Number + 1)) + 1u;
	}

	OLED_ShowNum(Line, (uint8_t)(Column + 1u), magnitude, Length);
}

/**
  * @brief  OLED 显示十六进制数字。
  * @param  Line 起始行位置，范围：1~4
  * @param  Column 起始列位置，范围：1~16
  * @param  Number 要显示的数字
  * @param  Length 显示长度，范围：1~8
  */
void OLED_ShowHexNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length)
{
	uint8_t i;
	uint8_t single;

	for (i = 0u; i < Length; i++)
	{
		if ((Column + i) > 16u)
		{
			break;
		}
		single = (uint8_t)(Number / OLED_Pow(16u, (uint32_t)(Length - i - 1u)) % 16u);
		OLED_ShowChar(Line, (uint8_t)(Column + i),
		              (char)((single < 10u) ? (single + (uint8_t)'0') : (single - 10u + (uint8_t)'A')));
	}
}

/**
  * @brief  OLED 显示二进制数字。
  * @param  Line 起始行位置，范围：1~4
  * @param  Column 起始列位置，范围：1~16
  * @param  Number 要显示的数字
  * @param  Length 显示长度，范围：1~16
  */
void OLED_ShowBinNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length)
{
	uint8_t i;

	for (i = 0u; i < Length; i++)
	{
		if ((Column + i) > 16u)
		{
			break;
		}
		OLED_ShowChar(Line, (uint8_t)(Column + i),
		              (char)(Number / OLED_Pow(2u, (uint32_t)(Length - i - 1u)) % 2u + (uint32_t)'0'));
	}
}

/**
  * @brief  OLED 初始化。
  */
void OLED_Init(void)
{
	Delay_ms(100u);			// 上电等待 OLED 内部复位完成
	OLED_I2C_Init();		// 硬件 I2C1 + GPIO

	OLED_WriteCommand(0xAE);	// 关闭显示

	OLED_WriteCommand(0xD5);	// 设置显示时钟分频比/振荡器频率
	OLED_WriteCommand(0x80);

	OLED_WriteCommand(0xA8);	// 设置多路复用率
	OLED_WriteCommand(0x3F);

	OLED_WriteCommand(0xD3);	// 设置显示偏移
	OLED_WriteCommand(0x00);

	OLED_WriteCommand(0x40);	// 设置显示开始行

	OLED_WriteCommand(0xA1);	// 设置左右方向，0xA1 正常

	OLED_WriteCommand(0xC8);	// 设置上下方向，0xC8 正常

	OLED_WriteCommand(0xDA);	// 设置 COM 引脚硬件配置
	OLED_WriteCommand(0x12);

	OLED_WriteCommand(0x81);	// 设置对比度控制
	OLED_WriteCommand(0xCF);

	OLED_WriteCommand(0xD9);	// 设置预充电周期
	OLED_WriteCommand(0xF1);

	OLED_WriteCommand(0xDB);	// 设置 VCOMH 取消选择级别
	OLED_WriteCommand(0x30);

	OLED_WriteCommand(0xA4);	// 设置整个显示打开/关闭

	OLED_WriteCommand(0xA6);	// 设置正常/倒转显示

	OLED_WriteCommand(0x8D);	// 设置充电泵
	OLED_WriteCommand(0x14);

	OLED_WriteCommand(0xAF);	// 开启显示

	OLED_Clear();			// OLED 清屏
}