# pc_host — 便携式单导联心电监测上位机骨架

上位机的协议帧重组、SD `.ECG` 解析与离线联调骨架，严格对齐
《便携式心电监测装置-工程实施方案-v2》第 7 节。核心协议与 SD 解析只依赖
Python 3.10+ 标准库；图形界面需要 `PySide6` + `pyqtgraph`，连接真实设备
（JDY-31，蓝牙 3.0 SPP）需要 `pyserial`。`bleak` 仅供旧命令行 `ble` 子命令，
图形界面不再使用。

## 目录结构

| 文件 | 职责 |
|---|---|
| `protocol.py` | CRC-16/MODBUS、int24 LE 编解码、帧编解码、`FrameStreamParser` 字节流重组状态机 |
| `sd_parser.py` | 64 B `ECG1` 文件头 + 512 B `EB01` 数据块解析、尾块/坏块容错、CSV 导出、合成 `.ECG` 工具 |
| `ble_receiver.py` | 旧 BLE/HC-08 链路的异步扫描 + Notify 骨架（仅命令行 `ble` 使用，`bleak` 延迟导入） |
| `mock.py` | 确定性合成心电流，供命令行 `mock` / `ble --mock` 与测试使用（图形界面不再使用） |
| `gui/core.py` | 与 Qt 无关的界面逻辑：10 秒波形缓冲、统计汇总、状态文案、串口名/描述整理、`.ECG` 回放数据 |
| `gui/alarm.py` | 与 Qt 无关的心率告警逻辑：设备告警位解析、本机 3 次确认 + 5 BPM 回差规则、提示文案 |
| `gui/window.py` | PySide6 + pyqtgraph 桌面窗口（波形、心率、告警提示、连接状态、传输统计） |
| `gui/serial_worker.py` | 后台线程用 `pyserial` 打开串口、只读不写，向界面发送帧、统计与断链事件 |
| `gui/ble_worker.py` | 旧 BLE/HC-08 链路的后台线程（图形界面已不再使用） |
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

## 图形界面（`python -m pc_host gui`）

图形界面只提供串口数据源，不再内置模拟数据。真实设备是 JDY-31（蓝牙 3.0 SPP），
在电脑上表现为一个标准串口（本机为 `COM5`），上位机用 `pyserial` 以 115200 8N1
打开。启动后窗口处于“未连接”状态，波形区为空并提示“请选择串口后点击连接”，
心率和传输统计显示“无数据”；选择串口并点击“连接”后才开始接收波形。

### 安装（依赖只装在仓库内虚拟环境）

在仓库根目录执行（PowerShell）：

```powershell
# 1. 在 Worktree 内创建虚拟环境（已被 .gitignore 的 .venv-t011/ 忽略）
E:\Env\miniconda3\python.exe -m venv .venv-t011

# 2. 安装界面与串口依赖
.\.venv-t011\Scripts\python.exe -m pip install -r pc_host\requirements.txt

# 3. 启动
.\.venv-t011\Scripts\python.exe -m pc_host gui
```

也可以先激活再运行：

```powershell
.\.venv-t011\Scripts\Activate.ps1
python -m pc_host gui
```

> 不会向 `E:\Env\miniconda3` 等全局 Python 安装任何包；虚拟环境目录
> `.venv-t011/` 已被 `.gitignore` 忽略，提交中不含安装文件。

### 连接 JDY-31（真机步骤）

1. 给板子和 JDY-31 上电。
2. 在 Windows“设置 → 蓝牙和其他设备”中配对 JDY-31；配对成功后系统会分配
   一个出站串口，本机实测为 `COM5`（其他机器可能是 `COM3`、`COM6` 等）。
3. 启动界面，点击底部“串口”框的任意位置展开列表，再选择对应串口。蓝牙串口
   显示已配对设备的名称（例如 `COM5 · JDY-31-SPP`），其他串口显示自身描述；
   查不到设备名称时只显示串口名。列表右侧有清楚可见的下拉箭头；如果列表里没有
   目标设备，直接在同一个框里输入串口名（例如 `COM7`）即可，开始输入时列表会自动收起。
   成功收到过数据后，下次启动会自动选中上次的串口和波特率，但不会自动连接。
4. 在“波特率”下拉框选择速率，默认 **115200**；可选
   9600 / 19200 / 38400 / 57600 / 115200 / 230400。数据位、停止位、校验位固定为
   **8、1、无**，界面不提供修改。
5. 点击“连接”。界面进入“已连接”，波形开始滚动，“已收帧数 / 有效样本”持续增加；
   正常链路下“校验失败帧”为 0。
6. 需要停止时点击“断开”；关闭窗口时后台线程和串口会自动结束，进程可正常退出。

**像串口助手一样手动选择**：串口下拉框是可编辑的（点击框会先展开列表，
直接键入即可，输入时列表自动收起）。列表为空或目标设备未被枚举时
（例如驱动刚装好、串口还没出现在列表里），直接输入 `COM7` 再点“连接”即可，不强制
从列表中选择。手填的串口不存在或打不开时，界面显示“串口打开失败”并给出串口名和
系统原因（如“拒绝访问”“找不到端口”），程序保持运行，可改正后重试。

**状态文字**：未连接、正在连接、已连接（显示串口名）、连接断开；打开失败
（串口被占用、设备不存在）会显示“串口打开失败”和具体原因，程序不会崩溃。
串口打开成功后，连续 2 秒收不到有效数据（包括“打开了但一个字节都没来过”的
错误串口）会显示“连接断开”并自动关闭串口；已收过帧后中途静默同样按 2 秒
判断（两处共用 `pc_host.protocol.LINK_TIMEOUT_S`）。断开或连接断开后波形区
保留最后收到的波形并显示“连接断开”，不会清空，也不会回到模拟状态；可直接
重新点击“连接”。

**只收不发**：上位机只读取串口，不向设备写任何字节；本任务不实现心跳。

### 界面内容

- **波形主体**：250 SPS、最近 10 秒滚动窗，网格与 mV 刻度，绿色心电轨迹。
  串口数据会自动适配纵向范围（真实设备有约 1.6 mV 的直流偏置，固定 ±1.2 mV
  会把它裁到屏幕外）；文件回放保持固定量程。
- **心率**：大字 BPM，并显示“心率有效 / 心率过高 / 心率过低 / 心率无效 / 无数据”。
  正常为绿色、告警为红色、无效为琥珀色。
- **连接状态**：未连接 / 正在连接 / 已连接 / 串口打开失败 / 连接断开 / 文件回放。
- **传输统计**：已收帧数、校验失败帧、丢帧数、有效样本；未收到数据时显示“—”。
- **操作**：刷新/连接/断开串口、在可编辑下拉框中选择或手动输入串口名、
  选择波特率、提示音开关、导出本次数据为 CSV、打开 SD 卡 `.ECG` 文件回放、
  保存窗口截图（窗口自带的 `QWidget.grab()`）。底部数据源区域只有“串口设备”，
  没有模拟数据入口。

### 心率告警提示

设备固件在状态帧和波形帧的 `flags` 里都带 `ECG_FLAG_ALARM_ACTIVE`（协议 bit 2，
`FrameFlags.HR_ALARM`），状态帧还会带 `ECG_FLAG_ALARM_MUTED`（bit 3），并同时上报
`hr_x10`。因此上位机**以设备端告警状态为准**显示：波形区上方的横幅写明“心率过高”
或“心率过低”以及当前心率，心率卡片变红；设备判断使用的阈值是
`firmware/config/board_config.h` 中的 50/120 BPM、5 BPM 回差、连续 3 次确认。

`pc_host/gui/alarm.py` 另带一个与本机规则相同的纯 Python 状态机
（`HeartRateAlarmEvaluator`），用于没有告警位的旧固件或其它数据源；当前串口路径
不依赖它做判断。心率无效（`hr_x10 = 0xFFFF`）时只显示“心率无效”，绝不显示过高或
过低；断开连接时横幅和告警状态立即清空。右下角的“提示音：开/关”开关默认关闭，
打开后告警开始时响一次电脑提示音。

### 大幅度信号的显示性能

设备上传的点数固定在 250 SPS，卡顿来自绘制而不是串口。波形区每次刷新先对 2500 个
点做“每个屏幕像素列保留最小/最大值”的抽点（最多每像素列 2 个点），波峰、波谷和
首尾点都会保留；缓冲区里的原始采样不变，心率、统计、CSV 导出和文件回放照常使用
全部数据。当超过 30% 的相邻采样点跳变都大于当前纵向幅度的 10% 时（例如 ±1.5 mV、
50 Hz 的方波或正弦，已经密到画成实心色带），会自动关闭抗锯齿和发光层、改用分段
直线绘制，避免 Qt 在密集陡峭折线上做抗锯齿描边时出现秒级卡顿；信号恢复平滑后
自动切回原来的抗锯齿发光效果。

可重复测量脚本（用合成信号填满 10 秒缓冲，不占用串口；在装好界面依赖的虚拟环境里运行）：

```powershell
python tests\pc_host\bench_plot_refresh.py --repeats 30
```

输出每次刷新的上传/绘制耗时、可持续刷新次数，以及 12.5 Hz 定时器下的实际刷新节奏。
T-012 的修复前后数据见 `tasks/T-012.md` 第 5 节。

### 关于 `dropped_samples`（界面不显示）

`protocol.py` 按“上一帧波形 `start_index + count`”与“本帧 `start_index`”的差值
累计 `dropped_samples`。固件在 500 SPS 采样后做 2:1 抽点，只上传全局序号为
偶数的样本（250 SPS），所以相邻两帧的 `start_index` 相差 40，而每帧只有 20 个
样本；解析器把 20 的差值误判成丢样，导致真机数据上 `dropped_samples` 约为
`(波形帧数 - 1) × 20`（80 帧那批数据为 1480）。这不是真实丢样，`samples_total`
和波形本身是正确的。界面因此不展示该值；是否修正解析器由 GM 另开任务决定。

### 常用启动参数

```powershell
# 启动后为未连接状态，先选串口再点“连接”
python -m pc_host gui

# 启动即连接 COM5；不指定 --port 时先选串口再点“连接”
python -m pc_host gui --port COM5 --baudrate 115200

# 启动时直接回放 .ECG 文件
python -m pc_host gui --open-ecg ECG0001.ECG

# 自动截图并退出（用于留档；截图由窗口自己保存）
python -m pc_host gui --screenshot docs\screenshots\T-011-live-waveform.png `
  --screenshot-delay 3 --exit-after 5
```

截图示例见 `docs/screenshots/T-011-startup.png`（启动未连接、波形区提示）、
`T-011-live-waveform.png`（COM5 真机实时波形，71 帧 / 1320 样本 / 校验失败 0）、
`T-011-device-list.png`（设备列表展开）、`T-011-disconnected.png`（能打开但没有数据的
串口在 2 秒后提示“连接断开”）、`T-011-manual-port-error.png`（手填 `COM7`
打不开时的提示）、`T-013-alarm.png`（设备上报 132 BPM 且告警位有效时，波形上方
显示“心率过高 · 当前 132 BPM”，心率卡片转红，提示音开关默认“关”）。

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
SD 多满块 + 尾块 + 坏块/截断容错、CSV 列与 `mv` 换算、串口名/描述整理、手填
串口名校验、波特率选项校验、串口线程的打开失败、收发只读（记录写调用并断言为 0）、
“先收到 1 帧再静默”与“打开后始终无数据”两种 2 s 断链、关窗时慢速打开仍会关闭串口。
界面与串口线程用例在缺少 PySide6/pyqtgraph 时自动跳过，因此在没有 Qt 的全局
Python 下也能全绿。

## 待实物确认项（不写死）

- JDY-31 在 Windows 上的串口号由系统配对结果决定（本机为 `COM5`），不要写死；
  界面通过 `pyserial.tools.list_ports` 让操作者选择。
- 上位机只接收数据，不向设备发送控制命令；协议无 ACK，丢帧统计仅用于评估链路质量。
- 真机联调链路：JDY-31 上电并配对 → 选择或手填串口 → 选择波特率（默认 115200）
  以 8N1 打开 → `FrameStreamParser` 重组 → CRC 通过进入 CSV/绘图（对应 V2 第
  7.6 节送达证据层级）。
- 旧 BLE/HC-08 命令行链路（`python -m pc_host ble`）仍保留，需要额外安装 `bleak`；
  不属于本任务验收范围。