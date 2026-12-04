/**
 * @file    HC08.c
 * @brief   HC-08 BLE 串口透传驱动实现（USART2，115200 8N1，轮询发送）。
 */
#include "stm32f10x.h"
#include "HC08.h"
#include "board_config.h"

#define HC08_USART              USART2
#define HC08_TX_PIN             ((uint16_t)(1u << BOARD_HC08_TX_PIN))
#define HC08_RX_PIN             ((uint16_t)(1u << BOARD_HC08_RX_PIN))
#define HC08_STATE_PIN          ((uint16_t)(1u << BOARD_HC08_STATE_PIN))

#define HC08_TXE_TIMEOUT        0x0000FFFFu

/**
  * @brief  USART2 与 STATE 引脚初始化：PA2 复用推挽、PA3 浮空输入、PB1 输入。
  */
void HC08_Init(void)
{
	GPIO_InitTypeDef GPIO_InitStructure;
	USART_InitTypeDef USART_InitStructure;

	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB, ENABLE);
	RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART2, ENABLE);

	/* PA2 = USART2_TX，复用推挽 */
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_InitStructure.GPIO_Pin = HC08_TX_PIN;
	GPIO_Init(GPIOA, &GPIO_InitStructure);

	/* PA3 = USART2_RX，浮空输入 */
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN_FLOATING;
	GPIO_InitStructure.GPIO_Pin = HC08_RX_PIN;
	GPIO_Init(GPIOA, &GPIO_InitStructure);

	/* PB1 = STATE，浮空输入；高/低有效待实物确认 */
	GPIO_InitStructure.GPIO_Pin = HC08_STATE_PIN;
	GPIO_Init(GPIOB, &GPIO_InitStructure);

	USART_InitStructure.USART_BaudRate = BOARD_BLE_UART_BAUD;
	USART_InitStructure.USART_WordLength = USART_WordLength_8b;
	USART_InitStructure.USART_StopBits = USART_StopBits_1;
	USART_InitStructure.USART_Parity = USART_Parity_No;
	USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
	USART_InitStructure.USART_Mode = USART_Mode_Tx | USART_Mode_Rx;
	USART_Init(HC08_USART, &USART_InitStructure);

	USART_Cmd(HC08_USART, ENABLE);
}

/**
  * @brief  轮询发送一段字节。
  * @note   每个字节等待 TXE 有上限；超时即刻返回 0，避免主循环卡死。
  */
uint8_t HC08_Send(const uint8_t *data, uint16_t len)
{
	uint16_t i;
	uint32_t timeout;

	if ((data == 0) || (len == 0u))
	{
		return 0u;
	}

	for (i = 0u; i < len; i++)
	{
		timeout = HC08_TXE_TIMEOUT;
		while (USART_GetFlagStatus(HC08_USART, USART_FLAG_TXE) == RESET)
		{
			if (--timeout == 0u)
			{
				return 0u;
			}
		}
		USART_SendData(HC08_USART, data[i]);
	}

	timeout = HC08_TXE_TIMEOUT;
	while (USART_GetFlagStatus(HC08_USART, USART_FLAG_TC) == RESET)
	{
		if (--timeout == 0u)
		{
			return 0u;
		}
	}

	return 1u;
}

/**
  * @brief  发送以 '\0' 结尾的字符串。
  */
uint8_t HC08_SendString(const char *text)
{
	uint16_t len = 0u;

	if (text == 0)
	{
		return 0u;
	}

	while ((text[len] != '\0') && (len < 0xFFFFu))
	{
		len++;
	}

	return HC08_Send((const uint8_t *)text, len);
}

/**
  * @brief  读取 STATE 引脚原始电平。
  */
uint8_t HC08_PollState(void)
{
	return (GPIO_ReadInputDataBit(GPIOB, HC08_STATE_PIN) == Bit_SET) ? 1u : 0u;
}