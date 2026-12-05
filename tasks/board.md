# 任务总表（仅 GM 在主分支维护）

> **防冲突**：并行 Worktree 中的子 Agent **严禁修改本文件**；验收标准、进展、阻塞与 QA 结论写入各自的 `tasks/T-XXX.md`（模板 [000-template.md](./000-template.md)）。风险等级与模型档位规则见 `AGENTS.md`。

**当前里程碑**：M3 固件外设驱动与 Keil 工程集成，以及 M4 上位机串口界面（T-005 至 T-016 已合入 `main`，真机待验证）
**当前风险 / 阻塞**：已合入的功能大多只经过编译、主机测试与独立审查，真机验证由老板进行；主循环按循环次数计时，心率/告警周期在真机上会偏慢（待另开卡改用 SysTick）；T-004 未经独立审查即合入，待补审；方案文档 V2 与 PRD 部分内容仍是旧设计（ADS1292R 等），尚未修订；AD8232 的模块增益、输出中点为待标定占位值；以下问题已记录、尚未安排任务：① 上位机“丢样本数”统计口径与设备端不一致（设备按 500 SPS 编号、上传 250 SPS），界面暂不显示该值；② 记录块里的心率与标志位一直写入无效值（`record_store_set_context` 无调用点）；③ `tests/pc_host/test_gui_qt.py` 有一项串口关闭时序的测试在高负载下偶发失败；④ 没插卡时按 KEY2 显示 `SD:ER` 而不是“无卡”；⑤ 心率告警静音期间上位机仍显示红色告警（与设备屏幕的 MUTE 不一致），待老板决定；⑥ HC-08 轮询发送约 6.4 ms 阻塞可能丢少量样本（DMA 待做）

状态流转：`todo` → `doing` → `review` → `done`（或 `blocked` / 打回 `todo`）

| ID | 标题 | 角色 | 风险 | 档位 | 依赖（须先合入 `main`） | 任务卡 | 状态 |
|---|---|---|---|---|---|---|---|
| T-001 | 搭建 STM32F103 固件分层骨架与纯 C 核心主机单测 | embedded | 黄 | L2 | - | [tasks/T-001.md](./T-001.md) | done |
| T-002 | 搭建 Python/bleak 上位机协议状态机与 SD 解析骨架 | backend | 黄 | L2 | - | [tasks/T-002.md](./T-002.md) | done |
| T-003 | 掌上便携心电仪外壳 3D 参数化建模、爆炸图与可打印 STL | blender3d | 黄 | L2 | - | [tasks/T-003.md](./T-003.md) | done |
| T-004 | 完整固件驱动 + Keil 工程集成（OLED I2C1/ADS1292R SPI1/HC08 USART2/SD SPI2） | embedded | 黄 | L2 | T-001 | [tasks/T-004.md](./T-004.md) | review（已合入 `6dd182f`，独立审查待补） |
| T-005 | 心电前端由 ADS1292R 改为 AD8232（ADC 定时采样驱动 + 主循环适配） | embedded | 黄 | L2 | T-004 | [tasks/T-005.md](./T-005.md) | done（已合入 `c5be11a`，真机待验证） |
| T-006 | OLED 心电波形页 + 审查遗留清理 | embedded | 黄 | L2 | T-005 | [tasks/T-006.md](./T-006.md) | done（已合入 `ff3760c`，真机待验证） |
| T-007 | AD8232 引脚调整到相邻引脚（OUTPUT PA4 / LO- PA5 / LO+ PA6） | embedded | 黄 | L2 | T-006 | [tasks/T-007.md](./T-007.md) | done（已合入 `53e8bff`，真机待验证） |
| T-008 | 界面改由按键切换，停用自动轮换 | embedded | 黄 | L2 | T-007 | [tasks/T-008.md](./T-008.md) | done（已合入 `60c723f`，已烧录，真机待验证） |
| T-009 | 上位机图形界面 Demo（模拟数据实时波形样稿） | frontend | 黄 | L2 | T-002 | [tasks/T-009.md](./T-009.md) | done（已合入 `f28b18f`） |
| T-010 | PC13 状态指示灯状态机 | embedded | 黄 | L2 | T-007 | [tasks/T-010.md](./T-010.md) | done（已合入 `0b2c6d2`，已烧录，真机待验证） |
| T-011 | 上位机改用串口连接 JDY-31，并增加设备列表 | frontend | 黄 | L2 | T-009 | [tasks/T-011.md](./T-011.md) | done（已合入 `4696560`） |
| T-012 | 上位机在信号幅度大时显示卡顿（缺陷） | frontend | 黄 | L2 | T-011 | [tasks/T-012.md](./T-012.md) | done（已合入 `f2ec832`） |
| T-013 | 上位机心率告警提示 | frontend | 黄 | L2 | T-012 | [tasks/T-013.md](./T-013.md) | done（已合入 `fa65098`） |
| T-014 | 固件加入 50 Hz 陷波滤波 | embedded | 黄 | L2 | T-007 | [tasks/T-014.md](./T-014.md) | done（已合入 `f6eba4b`，已烧录，真机待验证） |
| T-015 | 存储卡改成写真正的文件（FatFs） | embedded | 黄 | L2 | T-014 | [tasks/T-015.md](./T-015.md) | done（已合入 `9880b28`，已烧录，真机待验证；审查遗留 T-016） |
| T-016 | 存储卡写文件审查遗留：写卡失败提示、找文件编号时遇卡掉线中止、配置清理 | embedded | 黄 | L2 | T-015 | [tasks/T-016.md](./T-016.md) | done（已合入 `b9ef437`，已烧录，真机待验证） |
| T-017 | 串口选择框的可用性改进（点击展开、显示设备名称、记住上次串口） | frontend | 黄 | L2 | T-013 | [tasks/T-017.md](./T-017.md) | done（已合入 `6b43f9b`） |

## 已验收成果索引（项目长期资产，仅老板确认验收通过后由 GM 追加）
> 半年后想知道“项目已经能做什么”，先查本表；要查“当时怎么做的”，在 Orca 右侧 `Agent Session History` 按短标题搜回原聊天。

| 日期 | 成果名称（同短标题） | 交付了什么 | 怎么验证的 | 成果入口 / 提交号 |
|---|---|---|---|---|
| 2026-11-26 | 老白·心电 搭建STM32固件骨架与主机单测 | STM32F103 分层固件骨架（`Core`/`bsp`/`drivers`/`config`）、零动态内存纯 C 核心（`crc16_modbus`/`ecg_pipeline`/`hr_detector`/`ble_link`/`record_store`/`alarm`）、Keil MDK 接入指引与 `Monitoring_Lora` 差异对照 | `mingw64 gcc -std=c99 -Wall -Wextra -Werror` 编译与 `tests/firmware/run.ps1` 实测 1830 断言全 PASS（含 V2 7.2 标准帧与 60/90/120 BPM QRS） | `firmware/`、`tests/firmware/`（`98fb547`） |
| 2026-11-26 | 老白·心电 搭建Python上位机与SD解析骨架 | Python/`bleak` 字节流重组状态机（`AA 55` + `CRC-16/MODBUS`）、SD `.ECG`（64 B `ECG1` + 512 B `EB01`）解析与 CSV 导出、离线 `--mock` 模拟流 CLI | `python -m unittest discover -s tests/pc_host -v` 实测 52 项全 PASS（含 V2 7.2 标准帧、分片粘包与坏块容错），`pc_host mock` 实测通过 | `pc_host/`、`tests/pc_host/`（`57a240e`） |
| 2026-11-26 | 老白·心电 掌上便携外壳3D建模与渲染 | 方案 A `96×64×28 mm` 掌上圆角上下两层 M3 螺丝壳参数化 `bpy` 脚本、单工作文件 `.blend`、3 件可切片 STL（上盖/底壳/按键帽）与 4 张 1600×1200 多视角/内部爆炸渲染图 | 三件 STL 非流形边为 0、16 组模块穿模 0 处、逐孔贯通自检通过，4 张渲染图经 GM 与小霸总目检验收通过 | `scripts/blender/ecg_enclosure_a.py`、`assets/3d/`（`7646cfc`） |
| 2026-12-04 | 老白·心电 心电前端改AD8232与界面轮换 | Keil MDK 工程（标准外设库，ARM Compiler 6）内全外设驱动：OLED 硬件 I2C1、AD8232 心电采集（TIM3 触发 ADC1 500 SPS）、HC-08、microSD、按键/蜂鸣器/LED；`ecg_pipeline` 新增 µV 入口；两个文本界面每 3 s 自动轮换 | 主机单测 2680 条断言全通过；Keil 命令行编译 0 错误 0 警告；独立盲审通过（审查官—老包）。**仅到编译与主机测试为止，真机未验证**；三项数值（模块增益、输出中点、脱落电平）为待实测占位 | `firmware/mdk/`、`firmware/services/`（`c5be11a`） |
| 2026-12-04 | 老白·心电 OLED心电波形页与审查遗留清理 | OLED 驱动新增 1 KB 显存与像素绘图接口；新增波形页（上方 48 像素波形、下方一行心率与状态，每 100 ms 刷新），界面轮换顺序为 运行状态页、波形页、开机自检页；纯 C 波形换算模块（500 SPS 每 4 取 1、一屏 125 列即 1 秒、饱和与脱落列留空）；清理 T-005 审查遗留 4 项 | 主机单测 2715 条断言全通过；Keil 命令行编译 0 错误 0 警告；独立盲审通过（审查官—老包）。**仅到编译与主机测试为止，真机显示效果未验证**；纵向满量程为待标定占位值 | `firmware/mdk/`、`firmware/services/`（`ff3760c`） |
