/**
 * @file    LED.c
 * @brief   板载指示灯实现（PB11，高有效）。
 */
#include "stm32f10x.h"
#include "LED.h"
#include "board_config.h"

#define LED_PIN         ((uint16_t)(1u << BOARD_LED_PIN))

/**
  * @brief  LED 初始化：推挽输出，默认熄灭。
  */
void LED_Init(void)
{
	GPIO_InitTypeDef GPIO_InitStructure;

	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);

	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_InitStructure.GPIO_Pin = LED_PIN;
	GPIO_Init(GPIOB, &GPIO_InitStructure);

	LED_OFF();
}

/**
  * @brief  点亮 LED（高有效）。
  */
void LED_ON(void)
{
	GPIO_SetBits(GPIOB, LED_PIN);
}

/**
  * @brief  熄灭 LED。
  */
void LED_OFF(void)
{
	GPIO_ResetBits(GPIOB, LED_PIN);
}

/**
  * @brief  翻转 LED。
  */
void LED_Toggle(void)
{
	if (GPIO_ReadOutputDataBit(GPIOB, LED_PIN) == Bit_SET)
	{
		LED_OFF();
	}
	else
	{
		LED_ON();
	}
}