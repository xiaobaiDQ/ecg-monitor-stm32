# 技术栈与架构决策（STACK & ADR）

> 本项目为嵌入式固件（STM32F103C8T6）+ 电脑端上位机（Python + `bleak`）双端协作项目，依据 [便携式心电监测装置-工程实施方案-v2.md](../便携式心电监测装置-工程实施方案-v2.md) 方案 B 冻结。

## 1. 嵌入式工具链与本机探测结果（2026-11-26 实测）

| 项 | 选型 / 本机路径 | 用途与说明 |
|---|---|---|
| 目标芯片 | `STM32F103C8T6` (Cortex-M3, 64 KB Flash, 20 KB SRAM) | 裸机前后台 + `SysTick`，禁用动态内存，编译须开 `-Os` 并核查 `.map` |
| 主力固件 IDE（老板倾向） | **Keil MDK (uVision)**：`E:\Prog\keil\UV4\UV4.exe`（含 `ARMCLANG`、`STLink`） | 后续真机工程编译与烧录（命令行：`UV4.exe -b <project>.uvprojx -o build.log`） |
| 备选/参考交叉工具链 | `arm-none-eabi-gcc`（`E:\Prog\STM32CubeIDE_2.1.1\...`）、`IAR 9.32`（`E:\Prog\IAR_9.32`） | `Monitoring_Lora` 参考工程为 STM32CubeMX 6.15.0 + STM32 HAL + IAR |
| 主机端 C 单测编译器 | **MinGW-w64 GCC**：`E:\DevTools\mingw64\bin\gcc.exe` + `CMake` (`E:\DevTools\CMake\bin\cmake.exe`) | 用于脱离硬件直接编译并运行 `firmware/services` 纯 C 算法/协议/状态机单元测试 |
| 烧录工具（仅登记，严禁未经确认执行） | ST-Link via Keil MDK / STM32CubeProgrammer | 真机烧录属物理硬件红灯，必须经确认后执行 |

## 2. 上位机技术栈

| 项 | 选型 / 本机路径 | 说明 |
|---|---|---|
| 运行环境 | Python 3.10+（本机 `E:\Env\miniconda3\python.exe`） | 跨平台桌面工具 |
| 电脑端连接 | `pyserial`（串口） | 连接 `JDY-31`（蓝牙 3.0 SPP）配对后生成的串口，115200 8N1；按串口列表选择设备 |
| 界面框架 | `PySide6`（Qt 6） | 桌面窗口；T-009 实测采用，界面相关单测在未安装 Qt 的环境下自动跳过 |
| 绘图与数据 | `pyqtgraph`、`numpy`（可选） | 250 SPS 实时波形（10 s 窗）+ CSV 导出 + SD `.ECG` 回放 |
| 测试 | `pytest` / `unittest` | 协议状态机、CRC-16/MODBUS、SD 块解析与异常流单测 |

## 3. 架构决策记录（轻量 ADR）

| 编号 | 日期 | 状态 | 关联任务 | 决策内容与原因 | 放弃的备选方案 |
|---|---|---|---|---|---|
| ADR-001 | 2026-11-23 | 已采纳 | INIT | 采用“L1 强模型定契约/审核心 + L2 高性价比模型写业务代码 + 2 次失败即停止并交 GM 判断”的分级调度策略 | 全程旗舰模型或全程小模型 |
| ADR-002 | 2026-11-26 | 已采纳 | INIT | 采用 V2 工程方案 B：500 SPS 本地 512 B 块记录、250 SPS BLE 抽点上传、定点简化 Pan-Tompkins、Python/`bleak` 上位机、裸机前后台、英文缩写 OLED | 500 SPS 全量 BLE 上传、RTOS、中文字库、手机 App |
| ADR-003 | 2026-11-26 | 已采纳 | T-001 | 固件严格分离“硬件无关纯 C 核心（`services/`）”与“板级/外设层（`bsp/`、`drivers/`）”，保证核心算法与协议可用本机 `mingw64 gcc` 离线单测，同时兼容 Keil MDK (`UV4.exe`) 工程组织 | 算法与 HAL 寄存器强耦合导致无板无法测试 |
| ADR-004 | 2026-11-26 | 已采纳 | T-001 | 参考 `https://github.com/xiaobaiDQ/Monitoring_Lora.git` 的 STM32F103C8T6 HAL / `SYS/` 驱动组织风格，但引脚与外设配置严格以 `docs/hardware/README.md` 为唯一真相源，不混用旧项目引脚 | 直接套用 `Monitoring_Lora` 的软件 I2C (`PB8/PB9`) 与 USART3 引脚 |
| ADR-005 | 2026-12-05 | 已采纳 | T-009、T-011 | 无线模块由 `HC-08`（BLE）改为 `JDY-31`（蓝牙 3.0 SPP 串口透传）：电脑端用 `pyserial` 打开配对后生成的串口，取代 `bleak` BLE 扫描与订阅。原因：老板实际购买的是 `JDY-31`，它不是 BLE 设备，`bleak` 无法连接；板子到电脑链路已实测可用（6 秒 80 帧、校验错误 0）。`pc_host/ble_receiver.py` 保留但界面不再使用 | 继续用 `HC-08` + `bleak`；电脑端同时维护 BLE 与串口两套连接 |
