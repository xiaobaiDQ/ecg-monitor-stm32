# 便携式单导联心电采集与监测系统（ecg-monitor-stm32）

基于 **STM32F103C8T6 + AD8232 + 0.96 寸 OLED + microSD (FatFs) + JDY-31 蓝牙串口** 与 **Python (`PySide6` + `pyqtgraph` + `pyserial`) 桌面上位机** 的便携式单导联心电采集、实时显示、本地记录与电脑端回放系统，配套参数化 3D 打印外壳模型。

> **免责声明**：本项目仅用于嵌入式原型验证、教学与课程演示，不构成医疗器械，不作医疗诊断依据。

---

## 系统概览

```text
三电极 (RA/LA/RL)
   │
   ▼
AD8232 心电模拟前端 (PA4 ADC1 / PA5 LO- / PA6 LO+)
   │ TIM3 500 Hz 触发 ADC1 采样
   ▼
STM32F103C8T6 (72 MHz, 64 KB Flash / 20 KB SRAM, 裸机前后台)
   ├─ 50 Hz 工频陷波 (Q15 二阶 IIR) ─→ 512 样本无锁环形缓冲
   ├─ 定点简化 Pan-Tompkins 心率检测 ─→ 越限告警 (蜂鸣器 PB10 / 状态灯 PC13)
   ├─ 125 Hz 抽点 ─→ 0.96" SSD1306 OLED (I2C1 PB6/PB7, 1 s 波形页 / 状态页 / 自检页)
   ├─ 500 SPS 原始流 ─→ microSD (SPI2 + FatFs, ECG0001.ECG, 512 B 块 + CRC16)
   └─ 250 SPS 抽点帧 ─→ USART2 (PA2/PA3 115200) ─→ JDY-31 蓝牙 3.0 SPP ─→ PC 上位机
```

## 核心特性

### 1. STM32 固件（`firmware/`）
- **Keil MDK 工程集成**：`firmware/mdk/`（STM32 标准外设库，ARM Compiler 6，`-Os` 优化），零动态内存分配。
- **采集与信号处理**：`TIM3` 触发 `ADC1` 500 SPS 采样，中断内执行 Q15 定点 **50 Hz 工频陷波滤波**（可由 `BOARD_FEATURE_ECG_NOTCH` 开关控制），随后进入无锁环形缓冲与定点简化 Pan-Tompkins 心率检测。
- **本地显示与按键交互**：1 KB 显存 OLED 实时波形页与运行状态/自检页，三键控制（`KEY1` 静音、`KEY2` 启停记录、`KEY3` 切页），`PC13` 状态灯按故障/告警/脱落/记录区分亮灭节奏。
- **FatFs 文件记录**：在 FAT32 存储卡根目录按序创建 `ECG0001.ECG`、`ECG0002.ECG`…（64 B `ECG1` 文件头 + 512 B `EB01` 数据块 + `CRC-16/MODBUS`，每 4 块约 1.28 s 自动 `f_sync`）。
- **主机端纯 C 单元测试**：核心算法与协议模块零硬件依赖，可在 Windows 本机直接用 GCC 编译运行。

### 2. 电脑端上位机（`pc_host/`）
- **桌面实时图形界面**：基于 `PySide6` + `pyqtgraph` + `pyserial`，根目录双击 [`start_host.bat`](start_host.bat) 即可启动。
- **蓝牙串口连接**：支持 `JDY-31` 配对串口自动识别与显示蓝牙设备名、点击展开选择、自动记住上次成功串口。
- **流畅波形与告警**：大幅信号峰值保留抽点防卡顿；支持心率过高/过低视觉告警与可关闭提示音；内置 `AA 55` 字节流重组状态机与 `CRC-16/MODBUS` 校验。
- **离线 `.ECG` 解析与导出**：命令行一键检查文件完整性并导出 CSV（`start_index,uv,mv,flags,hr_x10`），容错跳过损坏或掉电截断尾块。

### 3. 3D 打印外壳（`assets/3d/`、`scripts/blender/`）
- 掌上圆角上下两层 M3 螺丝壳（`96 × 64 × 28 mm`），提供单脚本参数化建模 [`scripts/blender/ecg_enclosure_a.py`](scripts/blender/ecg_enclosure_a.py)、工作文件 [`assets/3d/ecg_enclosure.blend`](assets/3d/ecg_enclosure.blend)、可切片 STL（`top_shell.stl` / `bottom_shell.stl` / `key_caps.stl`）及 4 张多视角/内部爆炸渲染图。
- *注：当前外壳内部模块占位按早期 `ADS1292R + HC-08` 尺寸预留，打印前可在脚本顶部参数区按 `AD8232 + JDY-31` 实测尺寸一键重生成。*

---

## 硬件连接速查

完整硬件真相源、BOM 与待实测标定项见 [`docs/hardware/README.md`](docs/hardware/README.md)。

| 外设 / 模块 | STM32F103C8T6 引脚 | 说明 |
|---|---|---|
| AD8232 `OUTPUT` / `LO-` / `LO+` | `PA4` / `PA5` / `PA6` | `ADC1_IN4` 500 SPS 采样 + 导联脱落输入（`SDN` 悬空） |
| 0.96" SSD1306 OLED (`SCL` / `SDA`) | `PB6` / `PB7` | 硬件 `I2C1` 400 kHz，地址 `0x3C` |
| JDY-31 蓝牙 (`RXD` / `TXD` / `STATE`) | `PA2` / `PA3` / `PB1` | `USART2` 115200 8N1（`STATE` 拟定） |
| microSD (`CS` / `SCK` / `MISO` / `MOSI`) | `PB12` / `PB13` / `PB14` / `PB15` | `SPI2` 模式 0，FAT32 |
| 按键 `KEY1` / `KEY2` / `KEY3` | `PB5` / `PB8` / `PB9` | 上拉输入低有效：静音 / 启停记录 / 切页 |
| 蜂鸣器 / 状态 LED | `PB10` / `PC13` | 蜂鸣器经 NPN 驱动；板载 `PC13` 状态指示灯 |
| SWD 调试口 | `PA13` (`SWDIO`) / `PA14` (`SWCLK`) | ST-Link 下载调试 |

---

## 快速上手

### 启动电脑端上位机
- **Windows 一键启动**：在仓库根目录双击 `start_host.bat`。
- **命令行启动**：
  ```powershell
  python -m pc_host gui
  ```
- **将 SD 卡 `.ECG` 文件转为 CSV**：
  ```powershell
  python -m pc_host inspect --input ECG0001.ECG
  python -m pc_host sd2csv --input ECG0001.ECG --output ECG0001.csv
  ```

### 运行单元测试（无需硬件）
- **固件纯 C 核心主机单测**（需 MinGW-w64 GCC）：
  ```powershell
  powershell -ExecutionPolicy Bypass -File .\tests\firmware\run.ps1
  ```
- **上位机协议与 SD 解析单测**（仅需 Python 3.10+ 标准库）：
  ```powershell
  python -m unittest discover -s tests/pc_host -v
  ```

---

## 仓库目录

```text
firmware/                 STM32F103C8T6 固件源码与 Keil MDK 工程（详见 firmware/README.md）
pc_host/                  Python 上位机 GUI、串口接收、协议与 SD 解析（详见 pc_host/README.md）
tests/                    固件主机端 C 单测与上位机 Python 单测
assets/3d/                3D 外壳 .blend、可打印 STL 与 4 视角渲染图
scripts/blender/          参数化 3D 外壳生成脚本（ecg_enclosure_a.py）
docs/hardware/README.md   硬件真相源（引脚、BOM、变更记录与待实测项）
docs/STACK.md             工具链、技术栈与架构决策记录（ADR）
docs/PRD.md               产品需求文档
tasks/board.md            任务总表、当前风险与已验收成果索引
start_host.bat            Windows 上位机双击启动脚本
AGENTS.md / roles/        OPC 多 Agent 协作规范与角色说明
```

## 当前状态与已知边界

- 固件主机单测、Keil MDK 编译、上位机单测及 `STM32 → JDY-31 → PC` 串口帧链路（6 秒 80 帧、0 校验错）均已验证。
- `AD8232` 增益/中点/脱落有效电平、`PC13` 有效电平与 FatFs 真卡长稳录放仍在实物标定与验证阶段；其他已记录待办（主循环 `SysTick` 计时、USART2 DMA、记录块心率/标志位写入等）统一跟踪在 [`tasks/board.md`](tasks/board.md)。
