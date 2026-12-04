/**
 * @file    Buzzer.c
 * @brief   有源蜂鸣器实现（PB10，NPN 驱动，高电平鸣响）。
 */
#include "stm32f10x.h"
#include "Buzzer.h"
#include "board_config.h"

#define BUZZER_PIN      ((uint16_t)(1u << BOARD_BUZZER_PIN))

/**
  * @brief  蜂鸣器初始化：推挽输出，默认关闭。
  */
void Buzzer_Init(void)
{
	GPIO_InitTypeDef GPIO_InitStructure;

	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);

	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_InitStructure.GPIO_Pin = BUZZER_PIN;
	GPIO_Init(GPIOB, &GPIO_InitStructure);

	Buzzer_OFF();
}

/**
  * @brief  鸣响。
  */
void Buzzer_ON(void)
{
	GPIO_SetBits(GPIOB, BUZZER_PIN);
}

/**
  * @brief  关闭。
  */
void Buzzer_OFF(void)
{
	GPIO_ResetBits(GPIOB, BUZZER_PIN);
}

/**
  * @brief  按布尔值设置开关。
  */
void Buzzer_Set(uint8_t on)
{
	if (on != 0u)
	{
		Buzzer_ON();
	}
	else
	{
		Buzzer_OFF();
	}
}