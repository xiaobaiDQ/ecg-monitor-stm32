/**
 * @file    main.c
 * @brief   裸机前后台主程序骨架（STM32F103C8T6）。
 *
 * 分层：Core（调度）→ services（纯 C 逻辑）→ drivers（外设）→ bsp（HAL 适配）。
 * 本文件不包含 STM32 HAL 头文件：HAL 初始化由 Keil 工程中的 CubeMX 生成代码
 * 与 bsp_* 桩实现补齐（见 firmware/README.md）。所有 TODO(HW) 均为待真机联调点，
 * 当前骨架在时钟初始化失败时进入安全停机，不会伪装成已运行。
 */
#include <stdint.h>
#include <stdbool.h>

#include "board_config.h"
#include "app.h"

#include "bsp_clock.h"
#include "bsp_tim.h"
#include "bsp_gpio.h"
#include "bsp_spi.h"
#include "bsp_i2c.h"
#include "bsp_uart.h"

#include "ads1292r.h"
#include "ssd1306.h"
#include "hc08.h"
#include "sdcard.h"

#include "ecg_types.h"
#include "ecg_pipeline.h"
#include "hr_detector.h"
#include "ble_link.h"
#include "record_store.h"
#include "alarm.h"

#define APP_DRAIN_MAX_SAMPLES   64u

static ecg_status_t s_status;
static uint16_t     s_hr_x10 = ECG_HR_INVALID;
static uint8_t      s_stream_flags;
static uint8_t      s_tx_frame[BLE_LINK_MAX_FRAME_BYTES];

static void fault_stop(void)
{
    /* TODO(HW): 按自检结果用指示灯编码故障（常亮/慢闪无卡/快闪前端错误）。 */
    for (;;) {
        bsp_gpio_write(BOARD_LED_PORT, BOARD_LED_PIN, true);
    }
}

static void board_gpio_setup(void)
{
    (void)bsp_gpio_config(BOARD_ADS1292R_CS_PORT, BOARD_ADS1292R_CS_PIN,
                          BSP_GPIO_MODE_OUT_PP);
    (void)bsp_gpio_config(BOARD_ADS1292R_RESET_PORT, BOARD_ADS1292R_RESET_PIN,
                          BSP_GPIO_MODE_OUT_PP);
    (void)bsp_gpio_config(BOARD_ADS1292R_START_PORT, BOARD_ADS1292R_START_PIN,
                          BSP_GPIO_MODE_OUT_PP);
    (void)bsp_gpio_config(BOARD_SD_CS_PORT, BOARD_SD_CS_PIN,
                          BSP_GPIO_MODE_OUT_PP);
    (void)bsp_gpio_config(BOARD_KEY1_PORT, BOARD_KEY1_PIN,
                          BSP_GPIO_MODE_IN_PULLUP);
    (void)bsp_gpio_config(BOARD_KEY2_PORT, BOARD_KEY2_PIN,
                          BSP_GPIO_MODE_IN_PULLUP);
    (void)bsp_gpio_config(BOARD_KEY3_PORT, BOARD_KEY3_PIN,
                          BSP_GPIO_MODE_IN_PULLUP);
    (void)bsp_gpio_config(BOARD_BUZZER_PORT, BOARD_BUZZER_PIN,
                          BSP_GPIO_MODE_OUT_PP);
    (void)bsp_gpio_config(BOARD_LED_PORT, BOARD_LED_PIN, BSP_GPIO_MODE_OUT_PP);
}

static void update_stream_flags(void)
{
    s_stream_flags = ble_link_status_flags(&s_status, false);
    if (ecg_pipeline_overflow_count() != 0u) {
        s_stream_flags |= ECG_FLAG_DATA_OVERFLOW;
    }
}

static void dispatch_sample(const ecg_sample_t *s)
{
    s_status.index = s->index;
    s_status.lead_off = ((s->flags & ECG_SAMPLE_FLAG_LEAD_OFF) != 0u) ? 1u : 0u;

    hr_detector_feed(s);

    if (s_status.recording != 0u) {
        (void)record_store_feed(s);
    }
#if BOARD_FEATURE_BLE
    (void)ble_link_feed_sample(s, s_hr_x10, s_stream_flags);
#endif
}

static void drain_ring(void)
{
    ecg_sample_t sample;
    uint16_t processed = 0u;

    if (ecg_pipeline_take_overflow_flag()) {
        /* 溢出：丢弃旧心率，继续消费最新样本（V2 第 8.3 节）。 */
        hr_detector_init();
        s_hr_x10 = ECG_HR_INVALID;
    }

    while ((processed < APP_DRAIN_MAX_SAMPLES) && ecg_pipeline_pop(&sample)) {
        dispatch_sample(&sample);
        ++processed;
    }
}

static void hr_task(uint32_t now_ms)
{
    uint16_t rr_ms = 0u;
    bool valid = false;

    (void)rr_ms;
    (void)hr_detector_get(&s_hr_x10, &rr_ms, &valid);
    s_status.hr_x10 = valid ? s_hr_x10 : ECG_HR_INVALID;

    (void)alarm_update(s_status.hr_x10, valid, ecg_pipeline_lead_off(), now_ms);
    s_status.alarm = (uint8_t)alarm_state();

    /* TODO(HW): 蜂鸣器/LED 交由按键与 UI 任务按 alarm_buzzer_on/led_on 驱动。 */
    update_stream_flags();
}

static void ble_task(void)
{
    uint16_t len;

    len = ble_link_take_frame(s_tx_frame, (uint16_t)sizeof(s_tx_frame));
    if (len != 0u) {
        (void)hc08_send(s_tx_frame, len);
    }
}

static void status_task(uint32_t now_ms)
{
    s_status.uptime_ms = now_ms;
    s_status.sd_state = record_store_has_error() ? (uint8_t)SD_ERROR
                                                 : (uint8_t)SD_IDLE;
    if ((s_status.recording != 0u) && (s_status.sd_state == (uint8_t)SD_IDLE)) {
        s_status.sd_state = (uint8_t)SD_RECORDING;
    }

    if (ble_link_queue_status(&s_status, ecg_pipeline_overflow_count() != 0u)) {
        ble_task();
    }
}

int main(void)
{
    uint32_t t_sample;
    uint32_t t_display;
    uint32_t t_hr;
    uint32_t t_ble;
    uint32_t t_sd;
    uint32_t t_key;
    uint32_t t_status;
    uint32_t now;

    if (!bsp_clock_init() || !bsp_tim_init()) {
        fault_stop();
    }

    board_gpio_setup();

    if (!bsp_spi_init(BSP_SPI_ADS1292R, 2250000u, 1u)) {
        fault_stop();
    }
#if BOARD_FEATURE_OLED
    if (!bsp_i2c_init(BOARD_OLED_I2C_HZ) || !ssd1306_init()) {
        /* TODO(HW): 显示失败只置显示错误并继续采集，不进入整机停机（V2 5.4）。 */
    }
#endif
    if (ads1292r_init() != ADS1292R_OK) {
        /* AFE ERR：按 V2 5.4/8.3 停止采集，仅保留 UI。 */
        fault_stop();
    }

    (void)bsp_uart_init(BOARD_BLE_UART_BAUD);
    (void)bsp_spi_init(BSP_SPI_SDCARD, 400000u, 0u);
    (void)sdcard_mount();

    ecg_pipeline_init();
    hr_detector_init();
    alarm_init();
    ble_link_init();
    (void)record_store_init(sdcard_record_write, 0);

    s_status.hr_x10 = ECG_HR_INVALID;
    s_status.sd_state = (uint8_t)SD_IDLE;

    now = bsp_tim_millis();
    t_sample = now;
    t_display = now;
    t_hr = now;
    t_ble = now;
    t_sd = now;
    t_key = now;
    t_status = now;

    for (;;) {
        now = bsp_tim_millis();

        if ((uint32_t)(now - t_sample) >= 2u) {
            t_sample = now;
            drain_ring();
        }
        if ((uint32_t)(now - t_display) >= BOARD_DISPLAY_REFRESH_MS) {
            t_display = now;
            /* TODO(HW): ui_render() 组装 1 KB 显存后 ssd1306_flush()。 */
        }
        if ((uint32_t)(now - t_hr) >= 2000u) {
            t_hr = now;
            hr_task(now);
        }
#if BOARD_FEATURE_BLE
        if ((uint32_t)(now - t_ble) >= 80u) {
            t_ble = now;
            ble_task();
        }
#endif
        if ((uint32_t)(now - t_sd) >= 100u) {
            t_sd = now;
            /* TODO(HW): record_store 满块后 sync；SD 写阻塞不得超过 500 ms。 */
        }
        if ((uint32_t)(now - t_key) >= 20u) {
            t_key = now;
            /* TODO(HW): 三键消抖与长短按（V2 第 6.7 节）。 */
        }
#if BOARD_FEATURE_BLE
        if ((uint32_t)(now - t_status) >= BOARD_BLE_STATUS_PERIOD_MS) {
            t_status = now;
            status_task(now);
        }
#endif
        /* TODO(HW): iwdg_feed() 放在所有时间片完成之后，禁止独立死循环喂狗。 */
    }
}

void ecg_app_on_drdy_isr(void)
{
    uint8_t raw[ADS1292R_DATA_FRAME_BYTES];

    if (ads1292r_read_data(raw) == ADS1292R_OK) {
        (void)ecg_pipeline_push_from_isr(raw);
    }
    /* TODO(HW): 导联脱落状态由主循环以较低频率读 LOFF_STAT 后调用
       ecg_pipeline_note_lead_off()，避免在 DRDY 中断里多做一次 SPI 事务。 */
}