# `firmware/` 固件骨架（STM32F103C8T6）

> 便携式单导联心电采集与监测系统固件。硬件唯一真相源是
> [`docs/hardware/README.md`](../docs/hardware/README.md)；本目录所有引脚宏集中在
> [`config/board_config.h`](config/board_config.h)，其它文件不得另立引脚。
>
> 当前状态：**分层骨架 + 纯 C 服务模块 + 主机单测**。`bsp/`、`drivers/` 为桩实现，
> 尚未接入 STM32 HAL、未在 Keil 编译、未上真机；凡标 `TODO(HW)` 的位置都是待联调点。

## 1. 目录结构

```text
firmware/
  config/board_config.h     引脚、频率、阈值、编译开关（唯一集中定义）
  Core/main.c               裸机前后台调度骨架（不依赖 HAL 头文件）
  Core/app.h                AD8232 采样中断钩子声明
  bsp/                      时钟、GPIO、SPI、I2C、UART、1 ms 时基（桩）
  drivers/                  hc08、ssd1306、sdcard（桩）
  services/                 纯 C99 核心，零硬件依赖、零动态内存：
    ecg_types.h             数据契约（V2 2.4 / 8.2）
    crc16_modbus.*          CRC-16/MODBUS
    ecg_notch.*             50 Hz 工频陷波（Q15 定点二阶 IIR）
    ecg_pipeline.*          24-bit 补码转 µV、512 样本环形缓冲、脱落去抖
    hr_detector.*           定点简化 Pan-Tompkins
    ble_link.*              2:1 抽点、0x11/0x12 帧、CRC 封装
    record_store.*          64 B 文件头 + 512 B 块（写回调注入）
    alarm.*                 越限确认、回差、静音状态机
    status_led.*            状态指示灯亮灭节奏（故障/告警/记录失败/脱落/记录）
```

数据流与 V2 第 2.1 / 5.5 节一致：

```text
TIM3 500 Hz -> ADC1 EOC ISR -> AD8232_IsrSample -> ecg_notch (50 Hz 陷波)
         -> ecg_pipeline_push_uv_from_isr(环形缓冲)
主循环   -> pop -> hr_detector / ecg_waveform / record_store / ble_link -> OLED / SD / HC-08
         -> alarm 状态机 -> 蜂鸣器 / LED
```

### 50 Hz 工频陷波（T-014）

`services/ecg_notch.c` 是纯 C99、零硬件依赖的二阶 IIR 陷波，默认启用，位置在
ADC 中断内、样本进入 `ecg_pipeline` 之前，因此屏幕、心率、蓝牙和存储卡拿到的
都是滤波后的信号。参数：采样率 500 SPS、中心 50 Hz、Q = 6（带宽约 8.3 Hz），
Q15 定点系数，逐点约 1~3 µs（Cortex-M3 @72 MHz，72 条指令量级，远小于 2 ms
采样间隔）。系数按 RBJ Audio EQ Cookbook 的 notch 公式生成，推导与数值见
`ecg_notch.h`、`ecg_notch.c` 与 `tasks/T-014.md` 第 5 节。

编译开关：`board_config.h` 的 `BOARD_FEATURE_ECG_NOTCH`，默认 `1`；置 `0` 后
采样路径与加入滤波前完全一致（主机测试断言数也回到基线）。

已知限制：陷波只能压低可测范围内的 50 Hz 干扰；放大器的输出若已被工频干扰
顶到电源轨（波形削平），滤波无法恢复，需先改善电极接触（尤其是右腿驱动电极）。

### 存储卡记录（T-015）

固件通过 FatFs 把记录写成标准文件，插到电脑上可直接打开；不再向固定原始扇区写入。

- **FatFs 版本与来源**：R0.11（Revision 32020，2015-02-09），从本机 Keil 器件包
  `E:\Prog\keil\pack\Keil\STM32F2xx_DFP\2.6.0\Middlewares\Third_Party\FatFs\src\`
  复制，原文件未修改；许可与来源见 `firmware/mdk/FatFs/SOURCE.txt`。
- **卡格式**：必须预先格式化为 **FAT32**（FAT16 亦可，推荐 FAT32；不支持 exFAT）。
  固件不格式化卡，卡上原有文件不会被破坏。
- **文件位置与命名**：写在卡根目录，文件名固定为 `ECG0001.ECG`、`ECG0002.ECG`……
  每次按 KEY2 开始记录时，从 `ECG0001` 起找第一个未被占用的编号新建文件，
  不会覆盖已有记录。
- **数据格式（与旧版相同）**：64 字节文件头（标识 `ECG1`）+ 若干 512 字节数据块
  （标识 `EB01`，每块 160 个 24-bit 采样，500 SPS）。每写满 4 个数据块（640 样本，
  约 1.28 s 数据）自动 `f_sync` 一次；按 KEY2 停止时关闭文件，保证数据完整落盘。
- **异常处理**：没有插卡、卡不可识别或非 FAT 卷时，自检页显示 `SD NOCARD` /
  `SD NOFAT`，不影响心电显示与蓝牙；写卡失败会立即停止记录并在状态行显示 `ER`，
  拔插卡后下次开始记录会重新初始化并新建文件。所有卡操作均有有限超时，不会死等。
- **电脑端转 CSV**（在仓库根目录执行）：

  ```powershell
  python -m pc_host sd2csv --input ECG0001.ECG --output ECG0001.csv
  ```

## 2. 主机端单元测试（无需硬件）

要求：`E:\DevTools\mingw64\bin\gcc.exe`（MinGW-w64 GCC，已在 2026-11-26 实测 16.1.0）。

```powershell
# 方式一：一键脚本（编译 + 运行）
powershell -ExecutionPolicy Bypass -File .\tests\firmware\run.ps1

# 方式二：手工命令（与验收记录一致）
E:\DevTools\mingw64\bin\gcc.exe -std=c99 -Wall -Wextra -Werror -O2 `
  -Ifirmware\services -Ifirmware\config `
  -o tests\firmware\build\firmware_tests.exe `
  tests\firmware\*.c firmware\services\*.c
.\tests\firmware\build\firmware_tests.exe
```

期望输出（尾行）：

```text
assertions: 2841, failures: 0
RESULT: PASS
```

覆盖范围：

- V2 第 7.2 节两条官方帧逐字节比对（波形帧 17 B / 状态帧 14 B）；
- `raw24_to_uv` 正负满量程、±1000 LSB 与零点；
- 环形缓冲满溢、丢弃计数、消费后恢复、序号空洞；
- 导联脱落 50 ms 置位 / 500 ms 恢复（25 / 250 样本 @500 SPS）；
- 饱和门限（±8388600 LSB）标记；
- 50 Hz 陷波：50 Hz 衰减 ≥ 20 dB（主机单测中精确 50 Hz 输入的稳态残差小于 1 µV，
  按浮点复算约 82 dB；±0.5 Hz 处约 18 dB）、5 Hz 与 40 Hz 幅度变化 ≤ ±1 dB、
  恒定输入稳态逐位不变、连续 10 万点不发散且回到恒定输入无漂移；
- 60 / 90 / 120 BPM 合成信号先过陷波再送入心率检测，结果仍在 ±5 BPM 内；
- 记录头 64 B、满块 160 样本、尾块补 0、CRC 覆盖 0~507；
- 记录写失败（文件头失败 / 数据块失败）后停录并置错误；
- SD 状态优先级：写失败优先于未挂载（已挂载 + 写失败 → `SD_ERROR`，界面显示 `ER`）；
- 文件名编号：`ECG0001.ECG`~`ECG9999.ECG` 生成、参数越界拒绝、跳过已占用编号、
  编号用尽返回失败、扫描遇读写错误立即返回失败（不再空转到 9999）；记录写入顺序为先 64 B 文件头、再 512 B 数据块；
- 合成 QRS 60 / 90 / 120 BPM 检测误差（实测 60.2 / 89.2 / 120.0 BPM），
  停搏 6 s 输出 `0xFFFF`，脱落/饱和样本不参与检测；
- 告警 3 次确认、5 BPM 回差、30 s 静音与复响、无效/脱落抑制、蜂鸣器与 LED 节奏；
- 状态指示灯六种节奏的时间边界与优先级（故障 > 告警 > 记录失败 > 脱落 > 记录 > 正常）。

> 合成波形只验证量纲与状态迁移，不代替 V2 第 10.1 节的真机比对（T-03 / T-04）。

## 3. Keil MDK 工程接入（尚未执行，不提交未验证的 `.uvprojx`）

目标：`STM32F103C8T6`，72 MHz，`-Os`，64 KB Flash / 20 KB SRAM。建议步骤：

1. 用 STM32CubeMX 新建 `STM32F103C8Tx` 工程：
   - HSE 8 MHz → PLL ×9 → 72 MHz；APB2 72 MHz、APB1 36 MHz；
   - 按 `board_config.h` 配置 ADC1（PA4，TIM3 TRGO 触发，500 SPS）、SPI2（microSD）、
     I2C1（PB6/PB7，400 kHz）、USART2（PA2/PA3，115200 8N1）、
     SysTick 1 ms、IWDG 2 s；
   - 在 Project 设置勾选 *Generate peripheral initialization as a pair of `.c/.h`
     files per peripheral*，便于 `bsp_*` 直接调用 `MX_SPI1_Init()` 等；
   - Toolchain 选 MDK-ARM V5。
2. Keil 工程分组建议：`Core`（本目录 `Core/` + CubeMX 生成的启动/系统文件）、
   `bsp`、`drivers`、`services`、`middleware/FatFs`、`CMSIS`。
   Include 路径加入 `firmware/config`、`firmware/services`、`firmware/bsp`、
   `firmware/drivers` 与 CubeMX 的 `Core/Inc`、HAL 驱动目录。
3. C/C++ 选项：C99、`-Os`、宏 `USE_HAL_DRIVER`、`STM32F103xB`；关闭
   semihosting/`printf` 浮点支持；不要开 `--specs=nano` 之外的额外库。
4. 中断接线（只改 CubeMX 生成文件的 `USER CODE` 区）：
   - `SysTick_Handler()` → `bsp_tim_tick_isr()`；
   - `ADC1_2_IRQHandler()` → 清 EOC 后调用 `AD8232_IsrSample()`（TIM3 触发 500 SPS）；
   - `IWDG` 初始化后由主循环末尾喂狗（当前 `main.c` 留 TODO）。
5. `bsp_*` 桩逐个替换为 HAL 实现后，`drivers/` 再按实物手册补寄存器配置。
   本骨架刻意未包含 HAL 源码与 `.uvprojx`，避免给出未经 Keil 编译验证的“可烧录工程”。
6. 链接后检查 `.map`：Flash 目标 ≤ 64 KB，RAM ≤ 20 KB，栈 ≥ 2 KB；`-Os` 下若超限，
   按 V2 第 3.5 节优先裁剪 FatFs（`FF_USE_LFN=0`、`FF_FS_TINY=1`）。

> 烧录属物理硬件红灯：ST-Link/Keil 下载命令只登记、未经确认不得执行。

## 4. 与参考仓库 `Monitoring_Lora` 的复用与避坑

参考仓库：`https://github.com/xiaobaiDQ/Monitoring_Lora.git`（同为 F103C8T6 + CubeMX + HAL）。

可借鉴：

- HAL 工程组织、STM32F103 72 MHz 时钟配置方式；
- `SYS/` 下 OLED / KEY / Buzzer 的模块化拆分风格与命名习惯；
- DMA 串口收发思路（本项目 USART2 仅发送）。

**严禁照搬的引脚**（以 `docs/hardware/README.md` 为准）：

| 功能 | `Monitoring_Lora`（旧） | 本项目（唯一真相源） |
|---|---|---|
| OLED | `PB8/PB9` 软件 I²C | `PB6/PB7` 硬件 I2C1 |
| 蜂鸣器 | `PB4` | `PB10`（NPN 驱动） |
| 串口 | `PB10/PB11` USART3 | `PA2/PA3` USART2 |
| 按键 | 旧工程自定义 | `PB5/PB8/PB9`，低有效上拉 |
| 指示灯 | — | `PC13`，有效电平待实测（当前按低电平点亮占位）；节奏见 `services/status_led.*` |
| 心电前端 | 无 | AD8232：OUTPUT `PA4`（ADC1_IN4）+ LO- `PA5` + LO+ `PA6`，SDN 不接 |
| microSD | 无 | SPI2 `PB12~PB15` |

另注：`PA15/PB3/PB4` 默认复用 JTAG，本项目暂不占用；`BOOT0` 需 10 kΩ 下拉。

## 5. 实现偏差与已知边界（需 QA / 真机复核）

1. **心率基线去除**：V2 6.2 写 `hp[n] = x[n] - x[n-200]`。主机测试发现该写法会把
   QRS 以负像复制到 400 ms 之后，60/90 BPM 合成波形出现双倍计数；当前实现改为
   “减去最近 200 点滑动均值”（同一 0.4 s 基线意图），主机测试 60/90/120 BPM 通过。
   该项属于算法实现偏差，需在真机数据上复核后再决定是否回写 V2。
2. **采样环 RAM**：V2 预算按 512 × 4 B ≈ 2 KB 估算；为保留每样本 flags 与全局序号
   （溢出后可检测丢样），实际静态占用为 `uv 2 KB + flags 0.5 KB + index 2 KB = 4.5 KB`。
   全系统静态 RAM 估算仍 < 20 KB，`-Os` 链接后需以 map 复核。
3. **导联脱落位**：AD8232 的 LO-/LO+ 有效电平待实测，`ecg_pipeline` 只做去抖；
   驱动每样本读 `BOARD_AD8232_LO_*` 引脚后调用 `ecg_pipeline_note_lead_off()` 注入，
   去抖在采样管道内按 500 SPS 完成。饱和判定按 ADC 码值接近 0 / 满量程实现。
4. **未实现/待接入**：AD8232 增益/输出中点/LO 有效电平标定、SSD1306 初始化序列、
   HC-08 波特率与 STATE 有效电平、IWDG 喂狗点、按键消抖。存储卡已接入 FatFs（见
   `firmware/mdk/FatFs/` 与第 1 节“存储卡记录”），真机读写稳定性待老板验证。
5. **测试边界**：主机单测只覆盖 `services/` 的纯逻辑；ADC/I²C/UART 时序、500 SPS 节拍抖动、
   SD 写卡阻塞、BLE 空口送达均未验证（V2 第 7.6 节送达证据层级）。

## 6. 待真机确认清单（摘自硬件真相源第 4 节）

- [ ] AD8232 输出中点码值、模块实际增益与 LO-/LO+ 有效电平；
- [ ] TIM3 实际 500 SPS 节拍、ADC1 采样时序与环缓冲溢出计数；
- [ ] 导联脱落检测在实物电极上的阈值与抖动；
- [ ] SSD1306 屏模组初始化序列与 I²C 400 kHz 稳定性；
- [ ] HC-08 出厂波特率、GATT UUID、STATE 引脚有效电平；
- [ ] `PC13` 指示灯有效电平（`BOARD_LED_ACTIVE_LOW` 当前按低电平点亮占位）；
- [ ] microSD 品牌兼容性、SPI2 18 MHz 下的写入稳定性与阻塞时间；
- [ ] 心率算法在真实心电（含 T 波、基线漂移、运动伪影）上的 R 波位置与 BPM 误差。

## 7. 红线提醒

- 不得凭记忆填写 AD8232/ADC 的增益、中点或有效电平；未核实前保持 `TODO(HW)`。
- 不得在未获老板单独确认前执行烧录、擦除或修改 Bootloader/OTA。
- 引脚变更必须先更新 `docs/hardware/README.md`（由 GM/老板确认），再改
  `board_config.h`；禁止直接改硬件真相源。