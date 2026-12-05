/**
 * @file    main.c
 * @brief   便携式单导联心电监测仪主程序（T-004 集成骨架，T-005 改 AD8232）。
 *
 * 初始化顺序：时钟 → NVIC 分组 → GPIO/外设（OLED I2C1 → AD8232 ADC1/TIM3 →
 * SD SPI2 → HC-08 USART2 → 按键/蜂鸣器/LED）→ services 层。
 *
 * 采样由 AD8232 驱动的 TIM3 500 Hz 触发 ADC1，ADC EOC 中断内直接入
 * ecg_pipeline；主循环只做消费：
 *   环形缓冲排空 → 心率检测 → BLE 组帧发送 → OLED 刷新（界面由 KEY3 切换）
 *   → 告警评估 → 按键扫描 → SD 记录。
 *
 * 已知限制（写入 tasks/T-004.md 验证记录）：
 *  - HC-08 为轮询发送（DMA 留 TODO），74 B 波形帧约阻塞 6.4 ms，期间会丢失
 *    少量样本；接入 DMA 后消除。
 *  - 记录改为 FatFs 文件（ECG0001.ECG 起，64 B 文件头 + 512 B 数据块），
 *    每 4 个数据块 f_sync 一次；卡须为 FAT32。
 *  - AD8232 输出中点、模块增益、LO-/LO+ 有效电平均待实测/标定。
 */
#include "stm32f10x.h"
#include <string.h>
#include <stdbool.h>

#include "Delay.h"
#include "board_config.h"
#include "ff.h"

#include "OLED.h"
#include "AD8232.h"
#include "HC08.h"
#include "SDCard.h"
#include "Key.h"
#include "LED.h"
#include "Buzzer.h"

#include "ecg_pipeline.h"
#include "ecg_waveform.h"
#include "hr_detector.h"
#include "ble_link.h"
#include "alarm.h"
#include "record_store.h"
#include "status_led.h"

#define MAIN_LOOP_TICK_MS       1u
#define KEY_SCAN_PERIOD_MS      10u
#define DISPLAY_PERIOD_MS       100u
#define ALARM_EVAL_PERIOD_MS    2000u
#define STATUS_FRAME_PERIOD_MS  1000u

/* 显示界面：由 KEY3 切换（老板 2026-12-05 确认按键模块已接）。
 * 顺序：运行状态页 → 波形页 → 开机自检页 → 循环。 */
#define UI_PAGE_STATUS          0u
#define UI_PAGE_WAVE            1u
#define UI_PAGE_SELFTEST        2u
#define UI_PAGE_COUNT           3u

/* 波形页版式：上方 48 px（OLED 第 0~5 页）画波形，下方第 4 行（第 6~7 页）文字。 */
#define WAVE_PAGE_TOP_PAGES     6u

static uint8_t  s_tx_frame[BLE_LINK_MAX_FRAME_BYTES];

/* 记录文件状态：FatFs 文件对象 + 是否已挂载 + 写失败标志。 */
static FATFS    s_fs;
static FIL      s_record_file;
static uint8_t  s_record_file_open;
static uint32_t s_record_data_blocks;   /* 已写数据块数（不含文件头） */
static uint8_t  s_sd_mounted;
static uint8_t  s_sd_write_error;

/* LCD 缓存，避免每 100 ms 全屏重绘 */
static uint16_t s_disp_hr_x10 = 0xFFFFu;
static uint8_t  s_disp_line3_valid;
static char     s_disp_line3[17];
/* 波形页第 4 行缓存（与状态页第 3 行分开，互不干扰） */
static uint8_t  s_disp_wave_valid;
static char     s_disp_wave[17];

/* AD8232/ADC 初始化失败：停止采集并在状态行保留错误提示。 */
static uint8_t  s_afe_fault;

/* 界面轮换状态 */
static uint8_t  s_ui_page = UI_PAGE_STATUS;
static uint8_t  s_ui_page_dirty;

static bool SD_FileWrite(void *ctx, const uint8_t *data, uint32_t len);
static uint8_t App_MountSd(void);
static record_store_name_status_t App_FileExists(void *ctx, const char *name);
static bool App_StartRecording(uint32_t now_ms);
static void App_CloseRecordFile(void);
static const char *App_SdStatusText(void);
static void Display_ShowPageFrame(uint8_t page);
static void Display_UpdateHr(uint16_t hr_x10, bool valid);
static void Display_UpdateStatus(const char *line3);
static void Display_UpdateWaveStatus(const char *line4);
static void Display_DrawWavePage(uint16_t hr_x10, bool hr_valid);
static void App_HandleKey(uint8_t key, uint32_t now_ms);

/**
  * @brief  FatFs 挂载（失败时清空挂载标志，下次记录前会重试）。
  * @note   f_mount(..., 1) 内部会调用 disk_initialize → SD_Init，完成卡识别；
  *         因此这里不再单独调用 SD_Init，避免重复初始化。
  * @retval 1 已挂载；0 无卡、卡不可识别或文件系统挂载失败。
  */
static uint8_t App_MountSd(void)
{
	if (s_sd_mounted != 0u)
	{
		/* 先解除上次挂载，避免卡换过之后仍引用旧卷。 */
		(void)f_mount(0, "", 0);
		s_sd_mounted = 0u;
	}

	if (f_mount(&s_fs, "", 1) != FR_OK)
	{
		return 0u;
	}

	s_sd_mounted = 1u;
	return 1u;
}

/**
  * @brief  FatFs 文件是否已存在；无法确认时返回 ERROR，让编号扫描立即停止。
  * @note   FR_NO_FILE 之外的错误（掉线、卷失效、超时）都不是“已占用”，
  *         否则卡掉线时会逐个编号做数千次必然失败的 f_stat。
  */
static record_store_name_status_t App_FileExists(void *ctx, const char *name)
{
	FILINFO fno;
	FRESULT fr;

	(void)ctx;
	if (name == 0)
	{
		return RECORD_STORE_NAME_TAKEN;
	}

	fr = f_stat(name, &fno);
	if (fr == FR_OK)
	{
		return RECORD_STORE_NAME_TAKEN;
	}
	if (fr == FR_NO_FILE)
	{
		return RECORD_STORE_NAME_FREE;
	}
	return RECORD_STORE_NAME_ERROR;
}

/**
  * @brief  记录层写回调：把 64 B 文件头 / 512 B 数据块写入 FatFs 文件。
  * @note   每写满 BOARD_RECORD_SYNC_BLOCK_COUNT（4）个数据块同步一次；
  *         文件头（64 B）不计入同步块数。任何失败都置错误并停止记录。
  */
static bool SD_FileWrite(void *ctx, const uint8_t *data, uint32_t len)
{
	UINT written = 0u;
	FRESULT fr;

	(void)ctx;

	if ((s_record_file_open == 0u) || (data == 0) || (len == 0u))
	{
		s_sd_write_error = 1u;
		return false;
	}

	fr = f_write(&s_record_file, data, (UINT)len, &written);
	if ((fr != FR_OK) || (written != (UINT)len))
	{
		s_sd_write_error = 1u;
		return false;
	}

	if (len == (uint32_t)RECORD_STORE_BLOCK_BYTES)
	{
		s_record_data_blocks++;
		if ((s_record_data_blocks % (uint32_t)BOARD_RECORD_SYNC_BLOCK_COUNT) == 0u)
		{
			if (f_sync(&s_record_file) != FR_OK)
			{
				s_sd_write_error = 1u;
				return false;
			}
		}
	}

	return true;
}

/**
  * @brief  开始记录：确保卡已挂载，从 ECG0001.ECG 起找未占用编号并新建文件。
  * @note   先打开文件，再由 record_store_start 写 64 B 文件头；任一步失败
  *         都会关闭并删除半成品文件，界面通过 s_sd_write_error 提示。
  */
static bool App_StartRecording(uint32_t now_ms)
{
	char name[RECORD_STORE_NAME_BYTES];
	uint32_t number = 0u;
	FRESULT fr;

	s_sd_write_error = 0u;

	if (s_sd_mounted == 0u)
	{
		if (App_MountSd() == 0u)
		{
			s_sd_write_error = 1u;
			return false;
		}
	}

	if (!record_store_pick_filename(App_FileExists, 0, name, sizeof(name), &number))
	{
		/* 编号用尽，或扫描时卡掉线/卷失效；下次开始记录前重新初始化卡。 */
		s_sd_write_error = 1u;
		s_sd_mounted = 0u;
		return false;
	}

	fr = f_open(&s_record_file, name, FA_CREATE_NEW | FA_WRITE);
	if (fr != FR_OK)
	{
		s_sd_write_error = 1u;
		s_sd_mounted = 0u;		/* 卡可能已拔出，下次强制重新初始化 */
		return false;
	}

	s_record_file_open = 1u;
	s_record_data_blocks = 0u;

	if (!record_store_start(now_ms))
	{
		(void)f_close(&s_record_file);
		s_record_file_open = 0u;
		(void)f_unlink(name);
		s_sd_write_error = 1u;
		return false;
	}

	return true;
}

/**
  * @brief  关闭当前记录文件：同步并关闭；失败时保留 SD 错误标志。
  */
static void App_CloseRecordFile(void)
{
	if (s_record_file_open != 0u)
	{
		if (f_sync(&s_record_file) != FR_OK)
		{
			s_sd_write_error = 1u;
		}
		if (f_close(&s_record_file) != FR_OK)
		{
			s_sd_write_error = 1u;
		}
		s_record_file_open = 0u;
	}
	s_record_data_blocks = 0u;

	if (s_sd_write_error != 0u)
	{
		s_sd_mounted = 0u;		/* 下次开始记录前重新初始化卡 */
	}
}

/**
  * @brief  存储卡状态文本（2 字符），与蓝牙状态帧共用同一优先级。
  * @note   写失败优先于未挂载：卡满/写超时时显示 ER，而不是误报无卡 NO。
  */
static const char *App_SdStatusText(void)
{
	switch (record_store_sd_state(s_sd_mounted != 0u, s_sd_write_error != 0u))
	{
		case SD_ERROR:   return "ER";
		case SD_IDLE:    return "OK";
		default:         return "NO";
	}
}

/**
  * @brief  绘制一个界面的静态框架；第 2/3 行由随后的增量刷新补齐。
  * @param  page UI_PAGE_STATUS / UI_PAGE_SELFTEST
  * @note   切换界面时调用：整屏重画并把行缓存置为失效，保证当次刷新周期
  *         内标题、心率、状态行全部更新，不留上一界面的残字。
  */
static void Display_ShowPageFrame(uint8_t page)
{
	OLED_Clear();

	/* 0xFFFE 与 ECG_HR_INVALID(0xFFFF) 不同，强制下一次刷新重画第 2 行 */
	s_disp_hr_x10 = 0xFFFEu;
	s_disp_line3_valid = 0u;
	s_disp_wave_valid = 0u;

	if (page == UI_PAGE_WAVE)
	{
		/* 波形页上方 48 px 由 Display_DrawWavePage() 在同一次刷新区间内画满，
		   下方第 4 行文字随后补齐；此处只负责清掉上一页残字。 */
		return;
	}

	OLED_ShowString(1, 1, (page == UI_PAGE_SELFTEST) ? "ECG SELFTEST" : "ECG MONITOR");
	OLED_ShowString(2, 1, "HR:--- BPM");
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
  * @brief  只在波形页第 4 行文字变化时刷新（16 列，短文本补空格）。
  */
static void Display_UpdateWaveStatus(const char *line4)
{
	char padded[17];
	uint8_t i;
	uint8_t ended = 0u;

	for (i = 0u; i < 16u; i++)
	{
		if ((ended == 0u) && (line4[i] == '\0'))
		{
			ended = 1u;
		}
		padded[i] = (ended != 0u) ? ' ' : line4[i];
	}
	padded[16] = '\0';

	for (i = 0u; i < 16u; i++)
	{
		if ((s_disp_wave_valid != 0u) && (s_disp_wave[i] == padded[i]))
		{
			continue;
		}
		OLED_ShowChar(4, (uint8_t)(i + 1u), padded[i]);
	}

	memcpy(s_disp_wave, padded, sizeof(padded));
	s_disp_wave_valid = 1u;
}

/**
  * @brief  组装波形页第 4 行：心率 + 当前状态（来自状态页已有信息）。
  */
static void Display_FormatWaveLine(char *line4, uint16_t hr_x10, bool hr_valid)
{
	uint16_t bpm;
	const char *state;
	uint8_t i;

	for (i = 0u; i < 16u; i++)
	{
		line4[i] = ' ';
	}
	line4[16] = '\0';

	(void)memcpy(line4, "HR:", 3u);
	if ((!hr_valid) || (hr_x10 == ECG_HR_INVALID))
	{
		line4[3] = '-';
		line4[4] = '-';
		line4[5] = '-';
	}
	else
	{
		bpm = (uint16_t)((hr_x10 + 5u) / 10u);
		if (bpm > 999u)
		{
			bpm = 999u;
		}
		line4[3] = (bpm >= 100u) ? (char)('0' + (bpm / 100u)) : ' ';
		line4[4] = (char)('0' + ((bpm / 10u) % 10u));
		line4[5] = (char)('0' + (bpm % 10u));
	}
	line4[6] = ' ';

	if (s_afe_fault != 0u)
	{
		state = "ERR ";
	}
	else if (ecg_pipeline_lead_off())
	{
		state = "LOFF";
	}
	else
	{
		switch (alarm_state())
		{
			case ALARM_HIGH:     state = "HIGH"; break;
			case ALARM_LOW:      state = "LOW "; break;
			case ALARM_SILENCED: state = "MUTE"; break;
			default:             state = "NORM"; break;
		}
	}
	(void)memcpy(&line4[7], state, 4u);
}

/**
  * @brief  画波形页：上方 48 px 波形 + 下方第 4 行文字。
  * @note   每 100 ms 只重画上方 6 页（768 B）；文字行由缓存判断是否变化。
  *         波形列 x = 1~125，左右各留 1~2 像素边距。
  */
static void Display_DrawWavePage(uint16_t hr_x10, bool hr_valid)
{
	char line4[17];
	int16_t prev_y = -1;
	uint8_t col;

	OLED_BufferClear();
	for (col = 0u; col < (uint8_t)ECG_WAVEFORM_COLUMNS; col++)
	{
		int16_t y = ecg_waveform_column(col);
		uint8_t x = (uint8_t)(col + 1u);

		if (y >= 0)
		{
			if (prev_y >= 0)
			{
				OLED_DrawLine((uint8_t)(x - 1u), (uint8_t)prev_y,
				              x, (uint8_t)y, 1u);
			}
			else
			{
				OLED_DrawPixel(x, (uint8_t)y, 1u);
			}
		}
		/* 无效列置 -1：下一段有效波形重新起笔，不跨空隙连线。 */
		prev_y = y;
	}

	(void)OLED_BufferFlushPages(0u, (uint8_t)WAVE_PAGE_TOP_PAGES);

	Display_FormatWaveLine(line4, hr_x10, hr_valid);
	Display_UpdateWaveStatus(line4);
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
		if (record_store_active() || (s_record_file_open != 0u))
		{
			/* 先写出尾块，再同步关闭文件，保证电脑上能看到完整 .ECG。 */
			(void)record_store_stop();
			App_CloseRecordFile();
		}
		else
		{
			(void)App_StartRecording(now_ms);
		}
	}
	else if (key == 3u)
	{
		/* KEY3：切到下一页（运行状态 → 波形 → 自检 → 循环）。 */
		s_ui_page = (uint8_t)((s_ui_page + 1u) % UI_PAGE_COUNT);
		s_ui_page_dirty = 1u;
	}
	else
	{
		/* 无按键事件 */
	}
}

/**
  * @brief  主程序。
  */
int main(void)
{
	ecg_sample_t sample;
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
	uint8_t afe_ok;

	NVIC_PriorityGroupConfig(NVIC_PriorityGroup_2);

	/* 显示最先点亮，便于确认最小系统与 I2C1 正常 */
	OLED_Init();
	s_ui_page = UI_PAGE_STATUS;
	Display_ShowPageFrame(s_ui_page);
	OLED_ShowString(3, 2, "INIT...");

	/* services 层先初始化，外设失败也能给出明确显示 */
	ecg_pipeline_init();
	ecg_waveform_init();
	hr_detector_init();
	ble_link_init();
	alarm_init();
	(void)record_store_init(SD_FileWrite, 0);
	hr_x10 = ECG_HR_INVALID;
	hr_valid = false;

	/* AD8232 初始化成功即启动 TIM3 + ADC1 500 SPS 采样；
	   失败则关闭采样，界面保留 ADC ERR。 */
	afe_ok = (AD8232_Init() == AD8232_OK) ? 1u : 0u;
	s_afe_fault = (afe_ok != 0u) ? 0u : 1u;
	if (afe_ok == 0u)
	{
		AD8232_Stop();
	}
	OLED_ShowString(3, 2, (afe_ok != 0u) ? "ADC OK      " : "ADC ERR     ");

	sd_ok = App_MountSd();
	if (afe_ok != 0u)
	{
		if (sd_ok != 0u)
		{
			OLED_ShowString(3, 2, "SD OK       ");
		}
		else
		{
			OLED_ShowString(3, 2, (SD_IsReady() != 0u) ? "SD NOFAT    " : "SD NOCARD   ");
		}
	}

	HC08_Init();
	Key_Init();
	Buzzer_Init();
	LED_Init();
	Delay_ms(300u);

	s_sd_write_error = 0u;

	/* 开机页就是状态页框架，无需再次整屏重画 */
	s_ui_page_dirty = 0u;

	while (1)
	{
		/* 采样在 ADC1 EOC 中断内完成（AD8232_IsrSample → ecg_pipeline）；
		   主循环只消费环形缓冲。 */

		/* 1) 排空环形缓冲：心率检测 / BLE 抽点 / SD 记录 */
		hr_detector_get(&hr_x10, &rr_ms, &hr_valid);
		(void)rr_ms;

		while (ecg_pipeline_pop(&sample))
		{
			uint8_t flags = 0u;

			/* 波形换算与界面无关，始终按 4:1 抽点，切页时不丢历史 */
			ecg_waveform_push_sample(&sample);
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

		/* 2b) 写卡失败后 record_store 会自动停录；关闭文件并保留错误提示。 */
		if ((s_record_file_open != 0u) && !record_store_active())
		{
			s_sd_write_error = 1u;
			App_CloseRecordFile();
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
			st.sd_state = (uint8_t)record_store_sd_state(s_sd_mounted != 0u,
			                                             s_sd_write_error != 0u);
			(void)ble_link_queue_status(&st, false);
		}

		/* 6) 告警评估（约 2 s 一次） */
		if ((now_ms - last_alarm_ms) >= ALARM_EVAL_PERIOD_MS)
		{
			last_alarm_ms = now_ms;
			(void)alarm_update(hr_x10, hr_valid, ecg_pipeline_lead_off(), now_ms);
		}

		/* 7) OLED 刷新：每 100 ms 增量刷新；界面由 KEY3 切换 */
		if ((now_ms - last_display_ms) >= DISPLAY_PERIOD_MS)
		{
			const char *alm;
			const char *sd;

			last_display_ms = now_ms;

			/* 整屏框架在同一刷新周期内补齐（界面只由 KEY3 切换，不再自动轮换） */
			if (s_ui_page_dirty != 0u)
			{
				Display_ShowPageFrame(s_ui_page);
				s_ui_page_dirty = 0u;
			}

			if (s_ui_page == UI_PAGE_WAVE)
			{
				/* 波形页：上方 48 px 波形 + 下方一行心率/状态，每 100 ms 刷新 */
				Display_DrawWavePage(hr_x10, hr_valid);
			}
			else
			{
				Display_UpdateHr(hr_x10, hr_valid);

				if (s_ui_page == UI_PAGE_SELFTEST)
				{
					/* 自检页：保留原开机页的 ADC / SD 结果 */
					(void)memset(line3, 0, sizeof(line3));
					if (s_afe_fault != 0u)
					{
						(void)memcpy(line3, "ADC:ERR", 7u);
					}
					else
					{
						sd = App_SdStatusText();
						(void)memcpy(line3, "ADC:OK SD:", 10u);
						(void)memcpy(&line3[10], sd, 2u);
					}
					Display_UpdateStatus(line3);
				}
				else if (s_afe_fault != 0u)
				{
					/* 前端初始化失败：停止采集后保留错误提示 */
					Display_UpdateStatus("ADC ERR");
				}
				else
				{
					sd = App_SdStatusText();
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
			}
		}

		/* 8) 按键扫描（10 ms） */
		if ((now_ms - last_key_ms) >= KEY_SCAN_PERIOD_MS)
		{
			uint8_t key;
			status_led_inputs_t led_in;

			last_key_ms = now_ms;
			key = Key_Scan();
			App_HandleKey(key, now_ms);

			Buzzer_Set((alarm_buzzer_on(now_ms) != false) ? 1u : 0u);

			led_in.afe_fault = (s_afe_fault != 0u);
			led_in.alarm_active = (alarm_state() != ALARM_NORMAL);
			led_in.record_error = (s_sd_write_error != 0u);
			led_in.lead_off = ecg_pipeline_lead_off();
			led_in.recording = record_store_active();

			if (status_led_on(&led_in, now_ms))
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