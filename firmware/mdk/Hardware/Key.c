/**
 * @file    Key.c
 * @brief   3 键扫描实现（低有效上拉，PB5/PB8/PB9）。
 *
 * 引脚以 docs/hardware/README.md 与 board_config.h 为准；旧底板工程的
 * PB1/PB11 是 HC-08 STATE 与 LED，已在本任务中纠正。
 */
#include "stm32f10x.h"
#include "Key.h"
#include "board_config.h"

#define KEY1_PIN        ((uint16_t)(1u << BOARD_KEY1_PIN))
#define KEY2_PIN        ((uint16_t)(1u << BOARD_KEY2_PIN))
#define KEY3_PIN        ((uint16_t)(1u << BOARD_KEY3_PIN))

/* 连续 2 次采样（约 20 ms @10 ms 周期）电平一致才认为稳定 */
#define KEY_DEBOUNCE_SAMPLES    2u

static uint8_t s_sample;      /* 上一次原始采样，bit0..2 = 1 表示按下 */
static uint8_t s_stable;      /* 去抖后的稳定状态 */
static uint8_t s_debounce;    /* 原始采样保持计数 */
static uint8_t s_reported;    /* 已上报过的按下状态，用于边沿检测 */

/**
  * @brief  按键 GPIO 初始化（上拉输入，低有效）。
  */
void Key_Init(void)
{
	GPIO_InitTypeDef GPIO_InitStructure;

	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);

	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_InitStructure.GPIO_Pin = KEY1_PIN | KEY2_PIN | KEY3_PIN;
	GPIO_Init(GPIOB, &GPIO_InitStructure);

	s_sample = 0u;
	s_stable = 0u;
	s_debounce = 0u;
	s_reported = 0u;
}

/**
  * @brief  扫描按键，非阻塞。
  */
uint8_t Key_Scan(void)
{
	uint8_t raw = 0u;
	uint8_t i;
	uint8_t pressed;

	if (GPIO_ReadInputDataBit(GPIOB, KEY1_PIN) == Bit_RESET)
	{
		raw |= 0x01u;
	}
	if (GPIO_ReadInputDataBit(GPIOB, KEY2_PIN) == Bit_RESET)
	{
		raw |= 0x02u;
	}
	if (GPIO_ReadInputDataBit(GPIOB, KEY3_PIN) == Bit_RESET)
	{
		raw |= 0x04u;
	}

	if (raw == s_sample)
	{
		if (s_debounce < 0xFFu)
		{
			s_debounce++;
		}
	}
	else
	{
		s_sample = raw;
		s_debounce = 0u;
	}

	if ((s_debounce >= KEY_DEBOUNCE_SAMPLES) && (s_stable != raw))
	{
		s_stable = raw;
		s_debounce = 0u;
	}

	pressed = (uint8_t)(s_stable & (uint8_t)~s_reported);
	s_reported = s_stable;

	for (i = 0u; i < 3u; i++)
	{
		if ((pressed & (uint8_t)(1u << i)) != 0u)
		{
			return (uint8_t)(i + 1u);
		}
	}

	return 0u;
}

/**
  * @brief  兼容旧接口。
  */
uint8_t Key_GetNum(void)
{
	return Key_Scan();
}