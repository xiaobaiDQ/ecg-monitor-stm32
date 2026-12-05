/**
 * @file    LED.c
 * @brief   板载指示灯实现（PC13，有效电平见 BOARD_LED_ACTIVE_LOW）。
 */
#include "stm32f10x.h"
#include "LED.h"
#include "board_config.h"

#define LED_PIN         ((uint16_t)(1u << BOARD_LED_PIN))

/**
  * @brief  按 BOARD_LED_PORT 映射到 GPIO 端口。
  */
static GPIO_TypeDef *LED_Port(void)
{
	switch (BOARD_LED_PORT)
	{
	case BOARD_GPIO_PORT_A:
		return GPIOA;
	case BOARD_GPIO_PORT_B:
		return GPIOB;
	case BOARD_GPIO_PORT_C:
		return GPIOC;
	case BOARD_GPIO_PORT_D:
		return GPIOD;
	default:
		return GPIOB;
	}
}

/**
  * @brief  按 BOARD_LED_PORT 映射到对应端口的 APB2 时钟。
  */
static uint32_t LED_Clock(void)
{
	switch (BOARD_LED_PORT)
	{
	case BOARD_GPIO_PORT_A:
		return RCC_APB2Periph_GPIOA;
	case BOARD_GPIO_PORT_B:
		return RCC_APB2Periph_GPIOB;
	case BOARD_GPIO_PORT_C:
		return RCC_APB2Periph_GPIOC;
	case BOARD_GPIO_PORT_D:
		return RCC_APB2Periph_GPIOD;
	default:
		return RCC_APB2Periph_GPIOB;
	}
}

/**
  * @brief  当前输出是否表示“灯亮”（按有效电平换算）。
  */
static uint8_t LED_IsOn(void)
{
	uint8_t level = GPIO_ReadOutputDataBit(LED_Port(), LED_PIN);

#if (BOARD_LED_ACTIVE_LOW != 0)
	return (level == Bit_RESET) ? 1u : 0u;
#else
	return (level == Bit_SET) ? 1u : 0u;
#endif
}

/**
  * @brief  LED 初始化：推挽输出，默认熄灭。
  */
void LED_Init(void)
{
	GPIO_InitTypeDef GPIO_InitStructure;

	RCC_APB2PeriphClockCmd(LED_Clock(), ENABLE);

	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
	/* RM0008：PC13/PC14/PC15 输出速率不得超过 2 MHz（负载 ≤30 pF），故用 2 MHz 档。 */
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_2MHz;
	GPIO_InitStructure.GPIO_Pin = LED_PIN;
	GPIO_Init(LED_Port(), &GPIO_InitStructure);

	LED_OFF();
}

/**
  * @brief  点亮 LED。
  */
void LED_ON(void)
{
#if (BOARD_LED_ACTIVE_LOW != 0)
	GPIO_ResetBits(LED_Port(), LED_PIN);
#else
	GPIO_SetBits(LED_Port(), LED_PIN);
#endif
}

/**
  * @brief  熄灭 LED。
  */
void LED_OFF(void)
{
#if (BOARD_LED_ACTIVE_LOW != 0)
	GPIO_SetBits(LED_Port(), LED_PIN);
#else
	GPIO_ResetBits(LED_Port(), LED_PIN);
#endif
}

/**
  * @brief  翻转 LED 的亮灭状态。
  */
void LED_Toggle(void)
{
	if (LED_IsOn() != 0u)
	{
		LED_OFF();
	}
	else
	{
		LED_ON();
	}
}