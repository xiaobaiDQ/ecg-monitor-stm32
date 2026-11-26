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
#define BOARD_ECG_SAMPLE_RATE_HZ    500u    /* ADS1292R 通道 1 采样率 */
#define BOARD_ECG_GAIN              6u      /* PGA 增益 */
#define BOARD_ECG_VREF_MV           2420u   /* 内部参考 2.42 V */
#define BOARD_BLE_DECIMATION        2u      /* 500 SPS -> 250 SPS */
#define BOARD_BLE_FRAME_SAMPLES     20u     /* 每帧 20 样本，80 ms */
#define BOARD_BLE_STATUS_PERIOD_MS  1000u
#define BOARD_BLE_UART_BAUD         115200u
#define BOARD_RECORD_BLOCK_SAMPLES  160u    /* 512 B 块 = 160 x int24 */
#define BOARD_RECORD_BLOCK_BYTES    512u
#define BOARD_RECORD_FILE_VERSION   1u
#define BOARD_DISPLAY_REFRESH_MS    100u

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

/* ADS1292R：SPI1（PA4..PA7 / PA1 / PB0 / PA8）[拟定] */
#define BOARD_ADS1292R_CS_PORT          BOARD_GPIO_PORT_A
#define BOARD_ADS1292R_CS_PIN           4u
#define BOARD_ADS1292R_SCK_PORT         BOARD_GPIO_PORT_A
#define BOARD_ADS1292R_SCK_PIN          5u
#define BOARD_ADS1292R_MISO_PORT        BOARD_GPIO_PORT_A
#define BOARD_ADS1292R_MISO_PIN         6u
#define BOARD_ADS1292R_MOSI_PORT        BOARD_GPIO_PORT_A
#define BOARD_ADS1292R_MOSI_PIN         7u
#define BOARD_ADS1292R_DRDY_PORT        BOARD_GPIO_PORT_A
#define BOARD_ADS1292R_DRDY_PIN         1u      /* EXTI1，下降沿 */
#define BOARD_ADS1292R_RESET_PORT       BOARD_GPIO_PORT_B
#define BOARD_ADS1292R_RESET_PIN        0u      /* 低有效 */
#define BOARD_ADS1292R_START_PORT       BOARD_GPIO_PORT_A
#define BOARD_ADS1292R_START_PIN        8u      /* 高有效 */
/* CLKSEL / PWDN 硬件直连 DVDD，不占用 GPIO（docs/hardware/README.md） */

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

/* 蜂鸣器（NPN 驱动，PB10）与指示灯（高有效，PB11）[拟定] */
#define BOARD_BUZZER_PORT               BOARD_GPIO_PORT_B
#define BOARD_BUZZER_PIN                10u
#define BOARD_LED_PORT                  BOARD_GPIO_PORT_B
#define BOARD_LED_PIN                   11u

/* ------------------------------------------------------------------------- */
/* 编译期开关：默认全开；裁剪时必须在任务卡记录体积与功能影响                 */
/* ------------------------------------------------------------------------- */
#define BOARD_FEATURE_SD_RECORD         1
#define BOARD_FEATURE_BLE               1
#define BOARD_FEATURE_OLED              1

#endif /* BOARD_CONFIG_H */