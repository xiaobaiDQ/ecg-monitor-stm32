/**
 * @file    AD8232.c
 * @brief   AD8232 驱动实现（STM32F10x StdPeriph，TIM3 TRGO 触发 ADC1 单次转换）。
 *
 * 采样率：TIM3 时钟 72 MHz（APB1 36 MHz × 2），预分频 71 → 1 MHz，
 * 周期 1999 → 更新事件 2 ms 一次 = 500 SPS。
 * 转换结果由 ADC1 EOC 中断搬运，主循环只消费 ecg_pipeline。
 */
#include "stm32f10x.h"
#include "AD8232.h"
#include "board_config.h"
#include "ad8232_scale.h"
#include "ecg_pipeline.h"
#include "ecg_notch.h"

/* 陷波模块的采样率必须与板级采样率一致，否则中心频率会偏离 50 Hz。 */
#if (BOARD_FEATURE_ECG_NOTCH != 0) && (ECG_NOTCH_FS_HZ != BOARD_ECG_SAMPLE_RATE_HZ)
#error "ECG_NOTCH_FS_HZ must equal BOARD_ECG_SAMPLE_RATE_HZ"
#endif

/* ADC 校准最长等待循环数（72 MHz 下远大于校准所需时间，避免死等硬件）。 */
#define AD8232_CAL_TIMEOUT      1000000u

/* TIM3：1 MHz 计数，2000 个计数 = 2 ms = 500 SPS。 */
#define AD8232_TIM_PRESCALER    71u
#define AD8232_TIM_PERIOD       1999u

#define AD8232_OUT_PIN_MASK     ((uint16_t)(1u << BOARD_AD8232_OUT_PIN))
#define AD8232_LO_MINUS_MASK    ((uint16_t)(1u << BOARD_AD8232_LO_MINUS_PIN))
#define AD8232_LO_PLUS_MASK     ((uint16_t)(1u << BOARD_AD8232_LO_PLUS_PIN))

static void AD8232_GpioInit(void);
static ad8232_status_t AD8232_AdcInit(void);
static void AD8232_TimInit(void);
static void AD8232_NvicInit(void);
static uint8_t AD8232_ReadLeadOffRaw(void);
static uint8_t AD8232_ReadPin(GPIO_TypeDef *port, uint16_t pin);
static GPIO_TypeDef *AD8232_PortOf(board_gpio_port_t port);
static void AD8232_EnablePortClock(board_gpio_port_t port);

/**
  * @brief  board_config.h 的端口枚举映射到 StdPeriph 的 GPIOx 指针。
  * @note   引脚与端口只在 board_config.h 定义，本文件不再直接写 GPIOA/GPIOB。
  */
static GPIO_TypeDef *AD8232_PortOf(board_gpio_port_t port)
{
	switch (port)
	{
		case BOARD_GPIO_PORT_A: return GPIOA;
		case BOARD_GPIO_PORT_B: return GPIOB;
		case BOARD_GPIO_PORT_C: return GPIOC;
		case BOARD_GPIO_PORT_D: return GPIOD;
		default:                return GPIOA;
	}
}

/**
  * @brief  按 board_config.h 的端口定义使能对应 GPIO 时钟。
  */
static void AD8232_EnablePortClock(board_gpio_port_t port)
{
	switch (port)
	{
		case BOARD_GPIO_PORT_A: RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE); break;
		case BOARD_GPIO_PORT_B: RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE); break;
		case BOARD_GPIO_PORT_C: RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC, ENABLE); break;
		case BOARD_GPIO_PORT_D: RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOD, ENABLE); break;
		default:                break;
	}
}

/**
  * @brief  PA4 模拟输入；LO-/LO+ 上拉输入（有效电平待实测）。
  */
static void AD8232_GpioInit(void)
{
	GPIO_InitTypeDef GPIO_InitStructure;

	AD8232_EnablePortClock(BOARD_AD8232_OUT_PORT);
	AD8232_EnablePortClock(BOARD_AD8232_LO_MINUS_PORT);
	AD8232_EnablePortClock(BOARD_AD8232_LO_PLUS_PORT);

	/* OUTPUT：模拟输入，交由 ADC1_IN4 采样 */
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AIN;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_2MHz;
	GPIO_InitStructure.GPIO_Pin = AD8232_OUT_PIN_MASK;
	GPIO_Init(AD8232_PortOf(BOARD_AD8232_OUT_PORT), &GPIO_InitStructure);

	/* LO-/LO+：开漏/推挽模块都能读，先统一上拉输入；
	   若实物为低有效，改 BOARD_AD8232_LEAD_OFF_ACTIVE_HIGH 即可。 */
	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;
	GPIO_InitStructure.GPIO_Pin = AD8232_LO_MINUS_MASK;
	GPIO_Init(AD8232_PortOf(BOARD_AD8232_LO_MINUS_PORT), &GPIO_InitStructure);

	GPIO_InitStructure.GPIO_Pin = AD8232_LO_PLUS_MASK;
	GPIO_Init(AD8232_PortOf(BOARD_AD8232_LO_PLUS_PORT), &GPIO_InitStructure);
}

/**
  * @brief  ADC1：12 bit、右对齐、单通道、单次转换、TIM3_TRGO 外部触发。
  * @retval AD8232_ERR_ADC_CAL 校准超时。
  */
static ad8232_status_t AD8232_AdcInit(void)
{
	ADC_InitTypeDef ADC_InitStructure;
	uint32_t timeout;

	RCC_APB2PeriphClockCmd(RCC_APB2Periph_ADC1, ENABLE);
	RCC_ADCCLKConfig(RCC_PCLK2_Div6);		/* 72 MHz / 6 = 12 MHz ≤ 14 MHz */

	ADC_DeInit(ADC1);

	ADC_InitStructure.ADC_Mode = ADC_Mode_Independent;
	ADC_InitStructure.ADC_ScanConvMode = DISABLE;
	ADC_InitStructure.ADC_ContinuousConvMode = DISABLE;
	ADC_InitStructure.ADC_ExternalTrigConv = ADC_ExternalTrigConv_T3_TRGO;
	ADC_InitStructure.ADC_DataAlign = ADC_DataAlign_Right;
	ADC_InitStructure.ADC_NbrOfChannel = 1u;
	ADC_Init(ADC1, &ADC_InitStructure);

	ADC_RegularChannelConfig(ADC1, BOARD_AD8232_ADC_CHANNEL, 1u, ADC_SampleTime_55Cycles5);
	ADC_ExternalTrigConvCmd(ADC1, ENABLE);

	ADC_Cmd(ADC1, ENABLE);

	/* 校准：任何一步超时都返回错误，不无限等待硬件。 */
	timeout = AD8232_CAL_TIMEOUT;
	ADC_ResetCalibration(ADC1);
	while (ADC_GetResetCalibrationStatus(ADC1) != RESET)
	{
		if (--timeout == 0u)
		{
			return AD8232_ERR_ADC_CAL;
		}
	}

	timeout = AD8232_CAL_TIMEOUT;
	ADC_StartCalibration(ADC1);
	while (ADC_GetCalibrationStatus(ADC1) != RESET)
	{
		if (--timeout == 0u)
		{
			return AD8232_ERR_ADC_CAL;
		}
	}

	ADC_ITConfig(ADC1, ADC_IT_EOC, ENABLE);
	return AD8232_OK;
}

/**
  * @brief  TIM3 更新事件作为 ADC 外部触发（TRGO），500 SPS。
  */
static void AD8232_TimInit(void)
{
	TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure;

	RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM3, ENABLE);
	TIM_DeInit(TIM3);

	TIM_TimeBaseStructure.TIM_Prescaler = AD8232_TIM_PRESCALER;
	TIM_TimeBaseStructure.TIM_CounterMode = TIM_CounterMode_Up;
	TIM_TimeBaseStructure.TIM_Period = AD8232_TIM_PERIOD;
	TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1;
	TIM_TimeBaseStructure.TIM_RepetitionCounter = 0u;
	TIM_TimeBaseInit(TIM3, &TIM_TimeBaseStructure);

	TIM_SelectOutputTrigger(TIM3, TIM_TRGOSource_Update);
	TIM_ClearFlag(TIM3, TIM_FLAG_Update);
}

/**
  * @brief  ADC1_2 中断使能（采样搬运，优先级高于主循环）。
  */
static void AD8232_NvicInit(void)
{
	NVIC_InitTypeDef NVIC_InitStructure;

	NVIC_ClearPendingIRQ(ADC1_2_IRQn);
	NVIC_InitStructure.NVIC_IRQChannel = ADC1_2_IRQn;
	NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 1u;
	NVIC_InitStructure.NVIC_IRQChannelSubPriority = 0u;
	NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
	NVIC_Init(&NVIC_InitStructure);
}

/**
  * @brief  初始化前端并启动 500 SPS 采样。
  */
ad8232_status_t AD8232_Init(void)
{
	ad8232_status_t status;

	AD8232_GpioInit();
	AD8232_NvicInit();

#if (BOARD_FEATURE_ECG_NOTCH != 0)
	ecg_notch_init();
#endif

	status = AD8232_AdcInit();
	if (status != AD8232_OK)
	{
		AD8232_Stop();
		return status;
	}

	AD8232_TimInit();
	TIM_Cmd(TIM3, ENABLE);		/* 启动后由 TRGO 触发 ADC */
	return AD8232_OK;
}

/**
  * @brief  停止采样（幂等）。
  */
void AD8232_Stop(void)
{
	TIM_Cmd(TIM3, DISABLE);
	ADC_ExternalTrigConvCmd(ADC1, DISABLE);
	ADC_ITConfig(ADC1, ADC_IT_EOC, DISABLE);
	ADC_Cmd(ADC1, DISABLE);
}

/**
  * @brief  ADC 码值转 µV：uv = (code - 中点) × VREF / 4096 / 增益。
  * @note   中点与增益均来自 board_config.h 的待实测宏；实际换算在纯 C 的
  *         ad8232_scale.c 中完成（常数乘法 + 移位，避免中断内 64 位除法）。
  */
int32_t AD8232_CodeToUv(uint16_t code)
{
	return ad8232_code_to_uv(code);
}

/**
  * @brief  码值接近 0 或满量程即判饱和。
  */
uint8_t AD8232_IsSaturated(uint16_t code)
{
	uint16_t low;
	uint16_t high;

	low = (uint16_t)BOARD_AD8232_ADC_SATURATION_MARGIN;
	high = (uint16_t)(BOARD_AD8232_ADC_FULL_SCALE_CODES - 1u -
	                  BOARD_AD8232_ADC_SATURATION_MARGIN);

	if ((code <= low) || (code >= high))
	{
		return 1u;
	}
	return 0u;
}

/**
  * @brief  读一个 GPIO 输入电平。
  */
static uint8_t AD8232_ReadPin(GPIO_TypeDef *port, uint16_t pin)
{
	return (GPIO_ReadInputDataBit(port, pin) != Bit_RESET) ? 1u : 0u;
}

/**
  * @brief  LO-/LO+ 任一有效即判“原始脱落”。
  * @note   有效电平待实测，由 BOARD_AD8232_LEAD_OFF_ACTIVE_HIGH 选择。
  */
static uint8_t AD8232_ReadLeadOffRaw(void)
{
	uint8_t lo_minus;
	uint8_t lo_plus;

	lo_minus = AD8232_ReadPin(AD8232_PortOf(BOARD_AD8232_LO_MINUS_PORT),
	                          AD8232_LO_MINUS_MASK);
	lo_plus = AD8232_ReadPin(AD8232_PortOf(BOARD_AD8232_LO_PLUS_PORT),
	                         AD8232_LO_PLUS_MASK);

#if (BOARD_AD8232_LEAD_OFF_ACTIVE_HIGH != 0u)
	return ((lo_minus != 0u) || (lo_plus != 0u)) ? 1u : 0u;
#else
	return ((lo_minus == 0u) || (lo_plus == 0u)) ? 1u : 0u;
#endif
}

/**
  * @brief  ADC1 EOC 中断搬运：只读取、换算、入环。
  */
void AD8232_IsrSample(void)
{
	uint16_t code;
	int32_t uv;
	uint8_t saturated;

	code = (uint16_t)(ADC_GetConversionValue(ADC1) & 0x0FFFu);
	uv = AD8232_CodeToUv(code);
	saturated = AD8232_IsSaturated(code);

#if (BOARD_FEATURE_ECG_NOTCH != 0)
	/* 50 Hz 陷波放在入环之前：屏幕、心率、蓝牙、存储卡都使用滤波后的信号。 */
	uv = ecg_notch_process(uv);
#endif

	ecg_pipeline_note_lead_off(AD8232_ReadLeadOffRaw() != 0u);
	(void)ecg_pipeline_push_uv_from_isr(uv, saturated != 0u);
}