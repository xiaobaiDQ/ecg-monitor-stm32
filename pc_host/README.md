# pc_host — 便携式单导联心电监测上位机骨架

python/bleak 上位机的协议帧重组、SD `.ECG` 解析与离线联调骨架，严格对齐
《便携式心电监测装置-工程实施方案-v2》第 7 节。核心协议与 SD 解析只依赖
Python 3.10+ 标准库；图形界面需要 `PySide6` + `pyqtgraph`，真实 BLE 连接需要
`bleak`。

## 目录结构

| 文件 | 职责 |
|---|---|
| `protocol.py` | CRC-16/MODBUS、int24 LE 编解码、帧编解码、`FrameStreamParser` 字节流重组状态机 |
| `sd_parser.py` | 64 B `ECG1` 文件头 + 512 B `EB01` 数据块解析、尾块/坏块容错、CSV 导出、合成 `.ECG` 工具 |
| `ble_receiver.py` | 基于 `bleak` 的异步扫描 + Notify 订阅骨架（`bleak` 延迟导入） |
| `mock.py` | 确定性合成心电流，供离线 `--mock` 与测试使用 |
| `gui/core.py` | 与 Qt 无关的界面逻辑：10 秒波形缓冲、统计汇总、状态文案、`.ECG` 回放数据 |
| `gui/window.py` | PySide6 + pyqtgraph 桌面窗口（波形、心率、连接状态、传输统计） |
| `gui/ble_worker.py` | 把 `EcgBleReceiver` 放进后台线程，向界面发送帧、统计与断链事件 |
| `cli.py` / `__main__.py` | `sd2csv` / `inspect` / `mock` / `ble` / `gui` 命令行入口 |

## 协议对齐（V2 第 7.1～7.3 节）

上行帧（小端）：

```
偏移  长度  字段
0     2     SOF = AA 55
2     1     ver_type  0x11 波形帧 / 0x12 状态帧
3     1     seq       0..255 回绕
4     1     count     波形帧 1..20；状态帧 0
5     4     start_index u32
9     2     hr_x10     0xFFFF 表示无效
11    1     flags
12    3n    samples    int24 LE，微伏，补码
12+3n 2     crc16      CRC-16/MODBUS（覆盖 ver_type 到 payload 末尾）
```

- 帧长固定 `14 + 3*count` 字节（20 样本波形帧 74 B，状态帧 14 B）。
- `FrameStreamParser` 维护 256 B 缓冲：搜索 `AA 55`、校验类型/`count`、校验 CRC；
  任一失败丢弃帧头首字节并重新同步。
- 未知类型、`count > 20`、波形帧 `count == 0`、状态帧 `count != 0`、CRC 错误均拒绝。
- 通过 `seq` 统计丢帧、通过波形帧 `start_index` 统计丢样本；连续 2 s 无有效帧判定
  链路丢失并清空缓冲与同步状态。
- V2 第 7.2 节两条官方标准帧在单元测试中逐字节比对。

## SD `.ECG` 格式（V2 第 6.4、7.4 节）

64 B 文件头 magic `ECG1`（version=1、header_len=64、sample_rate=500、
channel_cfg=0x0001、gain=6）；随后是连续 512 B 数据块 magic `EB01`
（seq / start_index / count / flags / hr_x10 / 160×int24 / CRC）。

- 块 CRC 固定覆盖 `0..507` 字节；尾块不足 160 样本时补 0 且同样参与校验。
- 解析时按 `start_index` 排序后导出 CSV，列固定为
  `start_index,uv,mv,flags,hr_x10`，其中 `mv = uv / 1000.0`。
- 损坏块（magic/CRC 错）与掉电截断尾块会计入 `bad_blocks` 并跳过，不影响其前的
  好块。

## 图形界面 Demo（`python -m pc_host gui`）

窗口默认显示内置模拟心电波形，用于确认上位机方向；真实蓝牙是可选数据源。

### 安装（依赖只装在仓库内虚拟环境）

在仓库根目录执行（PowerShell）：

```powershell
# 1. 在 Worktree 内创建虚拟环境（已被 .gitignore 的 .venv-t009/ 忽略）
E:\Env\miniconda3\python.exe -m venv .venv-t009

# 2. 安装图形界面与 BLE 依赖
.\.venv-t009\Scripts\python.exe -m pip install -r pc_host\requirements.txt

# 3. 启动
.\.venv-t009\Scripts\python.exe -m pc_host gui
```

也可以先激活再运行：

```powershell
.\.venv-t009\Scripts\Activate.ps1
python -m pc_host gui
```

> 不会向 `E:\Env\miniconda3` 等全局 Python 安装任何包；虚拟环境目录
> `.venv-t009/` 已被 `.gitignore` 忽略，提交中不含安装文件。

### 界面内容

- **波形主体**：250 SPS、最近 10 秒滚动窗，网格与 mV 刻度，绿色心电轨迹。
- **心率**：大字 BPM，并显示“心率有效 / 心率无效 / 等待数据”。
- **连接状态**：模拟数据 / 正在连接 / 已连接 / 未找到设备 / 连接断开 / 文件回放。
- **传输统计**：已收帧数、校验失败帧、丢帧数、有效样本。
- **操作**：切换模拟数据或真实蓝牙、导出本次数据为 CSV、打开 SD 卡 `.ECG`
  文件回放、保存窗口截图（窗口自带的 `QWidget.grab()`，无需手动截屏）。

### 常用启动参数

```powershell
# 默认：模拟数据
python -m pc_host gui

# 真实蓝牙：扫描 HC-08 前缀；找不到设备或断开都会在界面明确提示，程序不崩
python -m pc_host gui --source ble --name-prefix HC-08 --scan-timeout 10

# 启动时直接回放 .ECG 文件
python -m pc_host gui --open-ecg ECG0001.ECG

# 自动截图并退出（用于留档；截图由窗口自己保存）
python -m pc_host gui --screenshot docs\screenshots\T-009-main.png `
  --screenshot-delay 3 --exit-after 5
```

截图示例见 `docs/screenshots/T-009-main.png`、`T-009-ble-not-found.png`、
`T-009-file-playback.png`。

## 命令行用法

在仓库根目录执行（本机 Python：`E:\Env\miniconda3\python.exe`）：

```powershell
# 离线合成流（可选按 1..20 字节随机分片，模拟 BLE MTU 拆包）
python -m pc_host mock --seconds 10 --fragment --out-csv mock.csv

# .ECG 转 CSV
python -m pc_host sd2csv --input ECG0001.ECG --output ECG0001.csv

# 查看 .ECG 文件摘要
python -m pc_host inspect --input ECG0001.ECG

# 连接真实设备（需要安装 bleak）
python -m pip install -r pc_host/requirements.txt
python -m pc_host ble --name-prefix HC-08 --duration 30 --out-csv live.csv

# 没有硬件时用同一入口跑离线流
python -m pc_host ble --mock --seconds 5

# 图形界面（需先按上一节安装虚拟环境）
python -m pc_host gui
```

## 测试

```powershell
E:\Env\miniconda3\python.exe -m unittest discover -s tests/pc_host -v
```

测试仅依赖标准库，覆盖：官方标准帧精确比对、1～20 字节任意分片与粘包/前置垃圾/伪
`AA 55` 重同步、CRC/类型/count 异常拒绝、2 s 断链、`seq` 回绕与丢帧丢样本统计、
SD 多满块 + 尾块 + 坏块/截断容错、CSV 列与 `mv` 换算。界面相关用例在缺少
PySide6/pyqtgraph 时自动跳过，因此在没有 Qt 的全局 Python 下也能全绿。

## 待实物确认项（不写死）

- HC-08 的 BLE 服务/特征 UUID、设备名前缀与连接参数：以实物扫描结果为准，
  `ble_receiver.py` 遍历所有服务并订阅具备 `notify` 属性的特征，不硬编码 UUID。
- 上位机只接收数据，不向设备发送控制命令；协议无 ACK，丢帧统计仅用于评估链路质量。
- 真机联调需在装有 `bleak` 且蓝牙适配器可用的环境验证：扫描到设备 → 订阅 Notify →
  CRC 通过进入 CSV/绘图（对应 V2 第 7.6 节送达证据层级）。