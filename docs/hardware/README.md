# 硬件真相源（Hardware Truth Source）

> 项目：便携式单导联心电采集与监测系统（`ecg-monitor-stm32`）
> 来源：整理自 [便携式心电监测装置-工程实施方案-v2.md](../../便携式心电监测装置-工程实施方案-v2.md) 与用户硬件框图（方案 B）
> 维护规则：本目录为硬件唯一真相源，嵌入式工程师只读核对；凡涉及更改引脚、供电/大功率输出或确认待实测项，必须先经 GM 转呈确认后再更新本文档。

---

## 1. 核心硬件清单（BOM 基线，不更换主控与核心模块）

| 模块 | 选型 | 关键规格 / 约束 | 核对状态 |
|---|---|---|---|
| 主控 MCU | **STM32F103C8T6** | Cortex-M3 @ 72 MHz，64 KB Flash，20 KB SRAM，LQFP48，3.3 V，保留 SWD | 框图已确定 |
| 心电模拟前端 (AFE) | **ADS1292R** | 24-bit，单导联仅用 CH1（500 SPS、PGA 增益 6、2.42 V 内参、RLD、导联脱落）；CH2 关闭/短接，不用呼吸阻抗 | 框图已确定（寄存器位值待按 TI SBAS502 手册复核） |
| 电极导联 | **三电极单导联（Lead I）** | `LA → IN1P`，`RA → IN1N`，`RL → RLD_OUT`；串联限流电阻 + 对地电容 + TVS/ESD | 框图已确定（阻容/TVS 具体型号待实测） |
| 显示屏 | **0.96 寸 SSD1306 OLED** | 128×64 单色，I²C 地址 `0x3C`（7-bit），400 kHz | 框图已确定 |
| 无线模块 | **HC-08 (BLE 4.0)** | 3.3 V TTL 串口透传，目标波特率 115200 8N1（仅设备→PC Notify）；天线区禁铺铜/走线/放电池 | 框图已确定（出厂波特率、GATT UUID、STATE 脚待实物确认） |
| 本地存储 | **microSD 卡座 (SPI)** | SPI 模式，FAT32，初始化 ≤400 kHz、运行 ≤18 MHz；无卡检测脚；近端 10 µF + 100 nF 去耦 | 框图已确定 |
| 人机交互 | **3 键 + 有源蜂鸣器 + LED** | 3 个低有效上拉按键；蜂鸣器经 NPN 三极管（如 S8050 + 1 kΩ + 续流二极管）驱动；LED 串 1 kΩ 高有效 | 框图已确定（引脚为拟定） |
| 供电与充电 | **USB-C 5 V → TP4056 → 3.7 V 锂电 → ME6211 (3.3 V)** | 无电源路径管理，需带保护板电芯；ME6211 输出 3V3_D / 3V3_A（磁珠/RC 隔离），AGND/DGND 单点连接；低于 ~3.5 V 无法稳压；无电量计/ADC 分压 | 框图已确定（电池容量与 PROG 电阻待实物确认） |

---

## 2. STM32F103C8T6 外设与引脚分配表

> **红灯提示**：标为「拟定」的引脚在接线或改动前须确认；`PA15/PB3/PB4` 默认复用 JTAG，本项目暂不占用。`BOOT0` 须 10 kΩ 下拉，`BOOT1 (PB2)` 保持低电平。

| 功能 | STM32 引脚 | 外设 / 总线 | 方向与模式 | 状态 | 依据 |
|---|---|---|---|---|---|
| ADS1292R CS | `PA4` | SPI1 NSS (软件控制) | 输出，3.3 V 推挽 | 拟定 | SPI1 |
| ADS1292R SCLK | `PA5` | SPI1 SCK | 输出，2.25 MHz，模式 1 (CPOL=0, CPHA=1) | 拟定 | SPI1 |
| ADS1292R MISO | `PA6` | SPI1 MISO | 输入，浮空/上拉 | 拟定 | SPI1 |
| ADS1292R MOSI | `PA7` | SPI1 MOSI | 输出，推挽 | 拟定 | SPI1 |
| ADS1292R DRDY | `PA1` | EXTI1 | 输入，下降沿中断 | 拟定 | EXTI1 |
| ADS1292R RESET | `PB0` | GPIO | 输出，低有效 | 拟定 | GPIO |
| ADS1292R START | `PA8` | GPIO | 输出，高有效 | 拟定 | GPIO |
| ADS1292R CLKSEL | — | 硬件直连 DVDD | 高 = 内部 2.048 MHz 振荡 | 拟定 | 手册 |
| ADS1292R PWDN | — | 硬件直连 DVDD | 高 = 正常工作 | 拟定 | 手册 |
| OLED SCL | `PB6` | I2C1 SCL | 复用开漏，400 kHz | **框图已给** | 框图 E 区 |
| OLED SDA | `PB7` | I2C1 SDA | 复用开漏，400 kHz | **框图已给** | 框图 E 区 |
| HC-08 RXD | `PA2` | USART2 TX | 复用推挽，115200 8N1 (DMA) | **框图已给** | 框图 F 区 |
| HC-08 TXD | `PA3` | USART2 RX | 浮空/上拉输入，115200 8N1 | **框图已给** | 框图 F 区 |
| HC-08 STATE | `PB1` | GPIO | 输入（连接状态，高/低有效待实物确认） | 拟定 / 待实物确认 | 框图未标注 |
| microSD CS | `PB12` | SPI2 NSS (软件控制) | 输出，推挽，低有效（外部上拉） | **框图已给** | SPI2 |
| microSD SCK | `PB13` | SPI2 SCK | 输出，≤18 MHz，模式 0 | **框图已给** | SPI2 |
| microSD MISO | `PB14` | SPI2 MISO | 输入，浮空/上拉 | **框图已给** | SPI2 |
| microSD MOSI | `PB15` | SPI2 MOSI | 输出，推挽 | **框图已给** | SPI2 |
| KEY1 (切页/保存) | `PB5` | GPIO | 输入，上拉，低有效 | 拟定 | 框图 D 区 |
| KEY2 (记录/设置) | `PB8` | GPIO | 输入，上拉，低有效 | 拟定 | 框图 D 区 |
| KEY3 (静音/+1) | `PB9` | GPIO | 输入，上拉，低有效 | 拟定 | 框图 D 区 |
| 蜂鸣器 | `PB10` | GPIO | 输出，推挽（经 NPN 驱动） | 拟定 | 框图 D 区 |
| 指示灯 LED | `PB11` | GPIO | 输出，推挽（1 kΩ 限流，高有效） | 拟定 | 框图 D 区 |
| SWDIO | `PA13` | SWD | 双向 | **框图已给** | J4 |
| SWCLK | `PA14` | SWD | 输入 | **框图已给** | J4 |

---

## 3. 与参考仓库 `Monitoring_Lora` 的硬件差异对照（防混用引脚）

参考仓库：`https://github.com/xiaobaiDQ/Monitoring_Lora.git`（同为 `STM32F103C8T6` + STM32CubeMX 6.15.0 + HAL，原工程为 IAR `EWARM`）：

- **可借鉴**：STM32F103C8T6 72 MHz 时钟与 HAL 工程组织、DMA 串口收发模式、`SYS/` 下 `OLED` / `KEY` / `Buzzer` 模块化代码风格。
- **严禁直接照搬的引脚差异**：
  - `Monitoring_Lora` 用 `PB8/PB9` 软件模拟 I2C 驱 OLED、`PB4` 驱蜂鸣器、`PB10/PB11` 做 USART3；
  - 本项目 **`PB6/PB7` 为硬件 `I2C1` 驱 OLED**，`PB8/PB9` 分配给 `KEY2/KEY3`，`PB10/PB11` 分配给蜂鸣器与指示灯（且需新增 `SPI1` 接 ADS1292R、`SPI2` 接 microSD、`EXTI1` 接 DRDY）。

---

## 4. 待实物确认清单（未确认前不得在代码中写死为“已实测”）

- [ ] `ADS1292R` 具体寄存器位定义、ID 值与导联脱落电流档位（需对照 TI SBAS502 实物手册逐项复核）
- [ ] `HC-08` 出厂默认波特率、AT 指令集、GATT 服务/Notify 特征 UUID、是否引出 `STATE` 引脚及有效电平
- [ ] 电池容量、`TP4056` 的 `PROG` 电阻档位（建议 ≤0.5C）与满载 3V3_D / 3V3_A 纹波
- [ ] 电极前端限流电阻、滤波电容、TVS 型号与 3V3_A 隔离磁珠/RC 参数
- [ ] 实际使用的 microSD 卡品牌与 FAT32 兼容性
