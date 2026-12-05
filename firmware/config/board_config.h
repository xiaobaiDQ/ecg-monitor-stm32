/**
 * @file    board_config.h
 * @brief   板级引脚与编译期配置的唯一集中定义。
 *
 * 硬件真相源：docs/hardware/README.md（只读核对，禁止在本工程其它文件另立引脚）。
 * 凡标注 [拟定] 的引脚/电平尚未经原理图与实物确认；改动前须按 AGENTS.md 走确认流程。
 * 本文件不包含任何 STM32 HAL 头文件，固件各层通过 bsp_* 接口访问硬件，
 * 便于主机端（mingw64 gcc）离线编译纯 C 服务模块。
 */
#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

#include <stdint.h>

#define BOARD_MCU_NAME          "STM32F103C8T6"
#define BOARD_SYSCLK_HZ         72000000u

/* ------------------------------------------------------------------------- */
/* 采样与协议参数（工程方案 V2 第 1.2 / 6.1 / 6.5 节，拟定初值）              */
/* ------------------------------------------------------------------------- */
#define BOARD_ECG_SAMPLE_RATE_HZ    500u    /* AD8232 定时采样率（500 SPS） */
#define BOARD_BLE_DECIMATION        2u      /* 500 SPS -> 250 SPS */
#define BOARD_BLE_FRAME_SAMPLES     20u     /* 每帧 20 样本，80 ms */
#define BOARD_BLE_STATUS_PERIOD_MS  1000u
#define BOARD_BLE_UART_BAUD         115200u
#define BOARD_RECORD_BLOCK_SAMPLES  160u    /* 512 B 块 = 160 x int24 */
#define BOARD_RECORD_BLOCK_BYTES    512u
#define BOARD_RECORD_FILE_VERSION   1u
#define BOARD_RECORD_SYNC_BLOCK_COUNT 4u  /* 每 4 个 512 B 数据块 f_sync 一次 */
#define BOARD_DISPLAY_REFRESH_MS    100u
/* 界面由 KEY3 切换；自动轮换已停用（2026-12-05）。此宏暂留给文档/测试引用。 */
#define BOARD_UI_PAGE_ROTATE_MS     0u

/* 告警默认阈值（V2 6.6 节；单位 BPM） */
#define BOARD_ALARM_DEFAULT_LOW_BPM     50u
#define BOARD_ALARM_DEFAULT_HIGH_BPM    120u
#define BOARD_ALARM_HYSTERESIS_BPM      5u
#define BOARD_ALARM_CONFIRM_COUNT       3u
#define BOARD_ALARM_MUTE_MS             30000u

/* ------------------------------------------------------------------------- */
/* GPIO 端口抽象（bsp_gpio 负责映射到 HAL）；不在此处写 HAL 符号             */
/* ------------------------------------------------------------------------- */
typedef enum {
    BOARD_GPIO_PORT_A = 0,
    BOARD_GPIO_PORT_B,
    BOARD_GPIO_PORT_C,
    BOARD_GPIO_PORT_D
} board_gpio_port_t;

/* AD8232 心电前端（docs/hardware/README.md 第 2 节，老板 2026-12-04 确认）：
 * OUTPUT → PA4（ADC1 通道 4，模拟输入）；LO- → PA5、LO+ → PA6（GPIO 输入）；
 * SDN 不接。 */
#define BOARD_AD8232_OUT_PORT           BOARD_GPIO_PORT_A
#define BOARD_AD8232_OUT_PIN            4u
#define BOARD_AD8232_LO_MINUS_PORT      BOARD_GPIO_PORT_A
#define BOARD_AD8232_LO_MINUS_PIN       5u
#define BOARD_AD8232_LO_PLUS_PORT       BOARD_GPIO_PORT_A
#define BOARD_AD8232_LO_PLUS_PIN        6u
/* ADC1 规则通道号（ADC1_IN4）；该通道必须与 BOARD_AD8232_OUT_PIN 所在引脚对应。 */
#define BOARD_AD8232_ADC_CHANNEL        4u

/* ------------------------------------------------------------------------- */
/* AD8232 模拟参数（未实测项集中在此，禁止当成已确认值）                     */
/* ------------------------------------------------------------------------- */
/* TODO(HW): 模块增益标称值未经核实，待按 ADI 数据手册与实物标定。
 * 1000 只是编译期占位值，不能据此宣称换算已准确。 */
#define BOARD_AD8232_MODULE_GAIN            1000u
/* TODO(HW): 输出中点电平待实测；2048 为 VREF/2 的假定值。 */
#define BOARD_AD8232_OUTPUT_MIDPOINT_CODE   2048u
/* TODO(HW): LO-/LO+ 检出脱落时的有效电平待实测；先按常见模块的高有效占位。 */
#define BOARD_AD8232_LEAD_OFF_ACTIVE_HIGH   1u
/* ADC 码值距 0 / 4095 的饱和保护余量（固件保护阈值，不是器件指标）。 */
#define BOARD_AD8232_ADC_SATURATION_MARGIN  16u
/* 12 bit ADC、VREF = 3.3 V（docs/hardware/README.md）。 */
#define BOARD_AD8232_ADC_VREF_UV            3300000u
#define BOARD_AD8232_ADC_FULL_SCALE_CODES   4096u

/* SSD1306 OLED：硬件 I2C1（PB6/PB7），7-bit 地址 0x3C */
#define BOARD_OLED_SCL_PORT             BOARD_GPIO_PORT_B
#define BOARD_OLED_SCL_PIN              6u
#define BOARD_OLED_SDA_PORT             BOARD_GPIO_PORT_B
#define BOARD_OLED_SDA_PIN              7u
#define BOARD_OLED_I2C_ADDR_7BIT        0x3Cu
#define BOARD_OLED_I2C_HZ               400000u
#define BOARD_OLED_WIDTH                128u
#define BOARD_OLED_HEIGHT               64u

/* HC-08：USART2（PA2 TX / PA3 RX）[STATE 引脚 PB1 待实物确认] */
#define BOARD_HC08_TX_PORT              BOARD_GPIO_PORT_A
#define BOARD_HC08_TX_PIN               2u
#define BOARD_HC08_RX_PORT              BOARD_GPIO_PORT_A
#define BOARD_HC08_RX_PIN               3u
#define BOARD_HC08_STATE_PORT           BOARD_GPIO_PORT_B
#define BOARD_HC08_STATE_PIN            1u
/* TODO(HW): STATE 引脚高/低有效待实物确认；未确认前不得据此判定已连接 */

/* microSD：SPI2（PB12..PB15），CS 低有效，外部上拉 */
#define BOARD_SD_CS_PORT                BOARD_GPIO_PORT_B
#define BOARD_SD_CS_PIN                 12u
#define BOARD_SD_SCK_PORT               BOARD_GPIO_PORT_B
#define BOARD_SD_SCK_PIN                13u
#define BOARD_SD_MISO_PORT              BOARD_GPIO_PORT_B
#define BOARD_SD_MISO_PIN               14u
#define BOARD_SD_MOSI_PORT              BOARD_GPIO_PORT_B
#define BOARD_SD_MOSI_PIN               15u

/* 按键：低有效上拉（PB5 / PB8 / PB9）[拟定] */
#define BOARD_KEY1_PORT                 BOARD_GPIO_PORT_B
#define BOARD_KEY1_PIN                  5u
#define BOARD_KEY2_PORT                 BOARD_GPIO_PORT_B
#define BOARD_KEY2_PIN                  8u
#define BOARD_KEY3_PORT                 BOARD_GPIO_PORT_B
#define BOARD_KEY3_PIN                  9u

/* 蜂鸣器（NPN 驱动，PB10）与指示灯（PC13）[拟定] */
#define BOARD_BUZZER_PORT               BOARD_GPIO_PORT_B
#define BOARD_BUZZER_PIN                10u
#define BOARD_LED_PORT                  BOARD_GPIO_PORT_C
#define BOARD_LED_PIN                   13u
/* TODO(HW): PC13 指示灯有效电平尚未上电实测；先按“低电平点亮”占位。 */
#define BOARD_LED_ACTIVE_LOW            1u

/* ------------------------------------------------------------------------- */
/* 编译期开关：默认全开；裁剪时必须在任务卡记录体积与功能影响                 */
/* ------------------------------------------------------------------------- */
#define BOARD_FEATURE_SD_RECORD         1
#define BOARD_FEATURE_BLE               1
#define BOARD_FEATURE_OLED              1

/* 50 Hz 工频陷波（T-014）。默认开启；置 0 后 ADC 采样路径与加入滤波前完全一致。
 * 用 #ifndef 包住，便于主机测试用 -DBOARD_FEATURE_ECG_NOTCH=0 验证关闭路径。 */
#ifndef BOARD_FEATURE_ECG_NOTCH
#define BOARD_FEATURE_ECG_NOTCH         1
#endif

#endif /* BOARD_CONFIG_H */