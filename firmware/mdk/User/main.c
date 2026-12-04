/**
 * @file    main.c
 * @brief   便携式单导联心电监测仪主程序（T-004 集成骨架）。
 *
 * 初始化顺序：时钟 → NVIC 分组 → GPIO/外设（OLED I2C1 → ADS1292R SPI1 →
 * SD SPI2 → HC-08 USART2 → 按键/蜂鸣器/LED）→ services 层。
 *
 * 主循环（1 ms 节拍，使用 Delay_ms，后续升级 SysTick）：
 *   DRDY 采样 → 环形缓冲排空 → 心率检测 → BLE 组帧发送 → OLED 刷新
 *   → 告警评估 → 按键扫描 → SD 记录。
 *
 * 已知限制（写入 tasks/T-004.md 验证记录）：
 *  - HC-08 为轮询发送（DMA 留 TODO），74 B 波形帧约阻塞 6.4 ms，期间会丢失
 *    少量 DRDY 样本；接入 DMA 后消除。
 *  - SD 仅扇区级读写，未挂载 FatFs；记录写入从块 2048 起，仅供 bring-up。
 *  - 导联脱落位（LOFF_STAT）定义未核实，暂不注入 ecg_pipeline_note_lead_off。
 */
#include "stm32f10x.h"
#include <string.h>
#include <stdbool.h>

#include "Delay.h"
#include "board_config.h"

#include "OLED.h"
#include "ADS1292R.h"
#include "HC08.h"
#include "SDCard.h"
#include "Key.h"
#include "LED.h"
#include "Buzzer.h"

#include "ecg_pipeline.h"
#include "hr_detector.h"
#include "ble_link.h"
#include "alarm.h"
#include "record_store.h"

#define MAIN_LOOP_TICK_MS       1u
#define KEY_SCAN_PERIOD_MS      10u
#define DISPLAY_PERIOD_MS       100u
#define ALARM_EVAL_PERIOD_MS    2000u
#define STATUS_FRAME_PERIOD_MS  1000u

/* 未挂载 FatFs 前的原始记录起点：跳过引导扇区与 FAT 区，仅用于 bring-up */
#define SD_RAW_START_BLOCK      2048u

static uint8_t  s_tx_frame[BLE_LINK_MAX_FRAME_BYTES];

static uint8_t  s_sector_buf[SD_BLOCK_SIZE];
static uint16_t s_sector_fill;
static uint32_t s_sd_next_block;
static uint8_t  s_sd_write_error;

/* LCD 缓存，避免每 100 ms 全屏重绘 */
static uint16_t s_disp_hr_x10 = 0xFFFFu;
static uint8_t  s_disp_line3_valid;
static char     s_disp_line3[17];

static bool SD_RawWrite(void *ctx, const uint8_t *data, uint32_t len);
static void SD_RawFlush(void);
static void Display_InitScreen(void);
static void Display_UpdateHr(uint16_t hr_x10, bool valid);
static void Display_UpdateStatus(const char *line3);
static void App_HandleKey(uint8_t key, uint32_t now_ms);

/**
  * @brief  记录层写回调：把 64 B 文件头 / 512 B 数据块拼成整扇区后写入 SD。
  * @note   未挂载 FatFs，直接覆盖块 2048 起的扇区，仅供 bring-up 验证。
  */
static bool SD_RawWrite(void *ctx, const uint8_t *data, uint32_t len)
{
	(void)ctx;

	if ((data == 0) || (SD_IsReady() == 0u))
	{
		s_sd_write_error = 1u;
		return false;
	}

	while (len > 0u)
	{
		uint16_t space = (uint16_t)(SD_BLOCK_SIZE - s_sector_fill);
		uint16_t chunk = (len < (uint32_t)space) ? (uint16_t)len : space;

		memcpy(&s_sector_buf[s_sector_fill], data, chunk);
		s_sector_fill = (uint16_t)(s_sector_fill + chunk);
		data += chunk;
		len -= chunk;

		if (s_sector_fill == (uint16_t)SD_BLOCK_SIZE)
		{
			if (SD_WriteBlock(s_sd_next_block, s_sector_buf) != SD_OK)
			{
				s_sd_write_error = 1u;
				return false;
			}
			s_sd_next_block++;
			s_sector_fill = 0u;
		}
	}

	return true;
}

/**
  * @brief  把未满的扇区补 0xFF 后写出（停止记录时调用）。
  */
static void SD_RawFlush(void)
{
	if ((s_sector_fill == 0u) || (SD_IsReady() == 0u))
	{
		return;
	}

	memset(&s_sector_buf[s_sector_fill], 0xFF, (size_t)(SD_BLOCK_SIZE - s_sector_fill));
	if (SD_WriteBlock(s_sd_next_block, s_sector_buf) != SD_OK)
	{
		s_sd_write_error = 1u;
		return;
	}
	s_sd_next_block++;
	s_sector_fill = 0u;
}

/**
  * @brief  开机静态界面。
  */
static void Display_InitScreen(void)
{
	OLED_Clear();
	OLED_ShowString(1, 1, "ECG MONITOR");
	OLED_ShowString(2, 1, "HR:--- BPM");
	OLED_ShowString(3, 2, "INIT...");
	OLED_ShowString(4, 2, "K1:MUTE K2:REC");
}

/**
  * @brief  只在心率数值变化时刷新第 2 行。
  */
static void Display_UpdateHr(uint16_t hr_x10, bool valid)
{
	uint16_t bpm;

	if (hr_x10 == s_disp_hr_x10)
	{
		return;
	}
	s_disp_hr_x10 = hr_x10;

	if (!valid || (hr_x10 == ECG_HR_INVALID))
	{
		OLED_ShowString(2, 4, "---");
		return;
	}

	bpm = (uint16_t)((hr_x10 + 5u) / 10u);
	if (bpm > 999u)
	{
		bpm = 999u;
	}
	OLED_ShowNum(2, 4, (uint32_t)bpm, 3);
}

/**
  * @brief  只在状态文本变化时刷新第 3 行（16 列）。
  */
static void Display_UpdateStatus(const char *line3)
{
	char padded[17];
	uint8_t i;

	for (i = 0u; i < 16u; i++)
	{
		padded[i] = (line3[i] == '\0') ? ' ' : line3[i];
		if (line3[i] == '\0')
		{
			i++;
			break;
		}
	}
	while (i < 16u)
	{
		padded[i] = ' ';
		i++;
	}
	padded[16] = '\0';

	for (i = 0u; i < 16u; i++)
	{
		if ((s_disp_line3_valid != 0u) && (s_disp_line3[i] == padded[i]))
		{
			continue;
		}
		OLED_ShowChar(3, (uint8_t)(i + 1u), padded[i]);
	}

	memcpy(s_disp_line3, padded, sizeof(padded));
	s_disp_line3_valid = 1u;
}

/**
  * @brief  按键处理。
  */
static void App_HandleKey(uint8_t key, uint32_t now_ms)
{
	if (key == 1u)
	{
		alarm_mute(now_ms);
	}
	else if (key == 2u)
	{
		if (record_store_active())
		{
			(void)record_store_stop();
			SD_RawFlush();
		}
		else if (SD_IsReady() != 0u)
		{
			s_sd_write_error = 0u;
			s_sector_fill = 0u;
			s_sd_next_block = SD_RAW_START_BLOCK;
			(void)record_store_start(now_ms);
		}
		else
		{
			s_sd_write_error = 1u;
		}
	}
	else
	{
		/* KEY3 预留：设置/翻页，后续里程碑实现 */
	}
}

/**
  * @brief  主程序。
  */
int main(void)
{
	ecg_sample_t sample;
	uint8_t raw[ADS1292R_DATA_FRAME_BYTES];
	uint16_t hr_x10;
	uint16_t rr_ms;
	bool hr_valid;
	uint32_t now_ms = 0u;
	uint32_t last_key_ms = 0u;
	uint32_t last_display_ms = 0u;
	uint32_t last_alarm_ms = 0u;
	uint32_t last_status_ms = 0u;
	char line3[17];
	uint8_t sd_ok;
	uint8_t ads_ok;

	NVIC_PriorityGroupConfig(NVIC_PriorityGroup_2);

	/* 显示最先点亮，便于确认最小系统与 I2C1 正常 */
	OLED_Init();
	Display_InitScreen();

	/* services 层先初始化，外设失败也能给出明确显示 */
	ecg_pipeline_init();
	hr_detector_init();
	ble_link_init();
	alarm_init();
	(void)record_store_init(SD_RawWrite, 0);
	hr_x10 = ECG_HR_INVALID;
	hr_valid = false;

	ads_ok = (ADS1292R_Init() == ADS1292R_OK) ? 1u : 0u;
	OLED_ShowString(3, 2, ads_ok ? "AFE OK      " : "AFE FAIL    ");

	sd_ok = (SD_Init() == SD_OK) ? 1u : 0u;
	OLED_ShowString(3, 2, sd_ok ? "SD OK       " : "SD NOCARD   ");

	HC08_Init();
	Key_Init();
	Buzzer_Init();
	LED_Init();
	Delay_ms(300u);

	s_sector_fill = 0u;
	s_sd_next_block = SD_RAW_START_BLOCK;
	s_sd_write_error = 0u;

	while (1)
	{
		/* 1) DRDY → 读 9 字节帧 → 入环形缓冲（标志由 EXTI1 置位） */
		if (ADS1292R_TakeDrdy() != 0u)
		{
			if (ADS1292R_ReadData(raw) == ADS1292R_OK)
			{
				(void)ecg_pipeline_push_from_isr(raw);
			}
		}

		/* 2) 排空环形缓冲：心率检测 / BLE 抽点 / SD 记录 */
		hr_detector_get(&hr_x10, &rr_ms, &hr_valid);
		(void)rr_ms;

		while (ecg_pipeline_pop(&sample))
		{
			uint8_t flags = 0u;

			hr_detector_feed(&sample);

			if ((sample.flags & ECG_SAMPLE_FLAG_LEAD_OFF) != 0u)
			{
				flags |= ECG_FLAG_LEAD_OFF;
			}
			if (record_store_active())
			{
				flags |= ECG_FLAG_RECORDING;
			}
			if (alarm_state() != ALARM_NORMAL)
			{
				flags |= ECG_FLAG_ALARM_ACTIVE;
			}
			(void)ble_link_feed_sample(&sample, hr_x10, flags);

			if (record_store_active())
			{
				(void)record_store_feed(&sample);
			}
		}

		/* 3) 缓冲溢出：丢弃的样本会破坏 RR 间期，重置心率算法 */
		if (ecg_pipeline_take_overflow_flag())
		{
			hr_detector_init();
		}

		/* 4) 有待发帧则经 HC-08 发出 */
		if (ble_link_frame_ready())
		{
			uint16_t len = ble_link_take_frame(s_tx_frame, (uint16_t)sizeof(s_tx_frame));

			if (len > 0u)
			{
				(void)HC08_Send(s_tx_frame, len);
			}
		}

		/* 5) 状态帧：每 1 s 入队，下一轮发出 */
		if ((now_ms - last_status_ms) >= STATUS_FRAME_PERIOD_MS)
		{
			ecg_status_t st;

			last_status_ms = now_ms;
			st.hr_x10 = hr_x10;
			st.uptime_ms = now_ms;
			st.index = ecg_pipeline_total_samples();
			st.lead_off = ecg_pipeline_lead_off() ? 1u : 0u;
			st.recording = record_store_active() ? 1u : 0u;
			st.alarm = (uint8_t)alarm_state();
			st.sd_state = (uint8_t)((SD_IsReady() == 0u) ? SD_NO_CARD :
			                        ((s_sd_write_error != 0u) ? SD_ERROR : SD_IDLE));
			(void)ble_link_queue_status(&st, false);
		}

		/* 6) 告警评估（约 2 s 一次） */
		if ((now_ms - last_alarm_ms) >= ALARM_EVAL_PERIOD_MS)
		{
			last_alarm_ms = now_ms;
			(void)alarm_update(hr_x10, hr_valid, ecg_pipeline_lead_off(), now_ms);
		}

		/* 7) OLED 刷新（数值变化才写屏，减少 I2C 阻塞） */
		if ((now_ms - last_display_ms) >= DISPLAY_PERIOD_MS)
		{
			const char *alm;
			const char *sd;

			last_display_ms = now_ms;
			Display_UpdateHr(hr_x10, hr_valid);

			sd = (SD_IsReady() == 0u) ? "NO" : ((s_sd_write_error != 0u) ? "ER" : "OK");
			switch (alarm_state())
			{
				case ALARM_HIGH:     alm = "HIGH"; break;
				case ALARM_LOW:      alm = "LOW";  break;
				case ALARM_SILENCED: alm = "MUTE"; break;
				default:             alm = "NORM"; break;
			}
			(void)memset(line3, 0, sizeof(line3));
			(void)memcpy(line3, "SD:", 3u);
			(void)memcpy(&line3[3], sd, 2u);
			(void)memcpy(&line3[6], record_store_active() ? "REC" : "---", 3u);
			(void)memcpy(&line3[10], "A:", 2u);
			(void)memcpy(&line3[12], alm, 4u);
			Display_UpdateStatus(line3);
		}

		/* 8) 按键扫描（10 ms） */
		if ((now_ms - last_key_ms) >= KEY_SCAN_PERIOD_MS)
		{
			uint8_t key;

			last_key_ms = now_ms;
			key = Key_Scan();
			App_HandleKey(key, now_ms);

			Buzzer_Set((alarm_buzzer_on(now_ms) != false) ? 1u : 0u);
			if (alarm_led_on(now_ms))
			{
				LED_ON();
			}
			else
			{
				LED_OFF();
			}
		}

		Delay_ms(MAIN_LOOP_TICK_MS);
		now_ms += MAIN_LOOP_TICK_MS;
	}
}