# EasyInput Beatbox

基于 EasyInput V2.0 与 ESP32-S3 制作的独立节拍器 / 鼓机：板端负责稳定走拍、实时发声和现场演奏，电脑端负责可视化、Pattern 编辑、叠录与同步。

> 板子守着拍子和声音。电脑只负责看见、改谱、同步。

本项目建立在 [CY-CHENYUE/easyinput-board-cy](https://github.com/CY-CHENYUE/easyinput-board-cy) 开发板项目之上。该仓库提供 EasyInput V2.0 的硬件资料、板级安全边界和 AI 开发上下文；本仓库在这套硬件基础上实现 Beatbox 的固件、音频引擎、音序器、网页应用与课程资料。

![EasyInput Beatbox 网页控制界面](docs/course/figures/png/07-beatbox-web-app.png)

## 项目是什么

EasyInput Beatbox 不是一个把按键事件发送给电脑后才发声的控制器，也不是浏览器里的节拍器网页。拔掉电脑后，开发板仍能独立完成节拍调度、声音播放、灯光反馈和 Live Pad 演奏；连接电脑后，网页或桌面应用会成为它的可视化编辑器。

| 阶段 | 目标 | 可验收的结果 |
| --- | --- | --- |
| P0 | 安全上电与第一声 click | RGB 正常点亮，扬声器播放短 click |
| P1 | 独立节拍器 | 编码器调 BPM，按键启停，灯光与声音同步 |
| P2 | 鼓机与音序器 | 六种鼓音、八键演奏、16 步、A/B、Fill、Swing |
| P3 | 电脑联动 | Pattern 编辑、状态同步、网页 REC 叠录与 MIDI 语义映射 |

核心原则是先建立可信的音频时间轴，再在同一时间轴上增加 click、Pattern、Live Pad、灯光和主机同步。

## 当前能力

- 60–240 BPM 独立节拍器，默认 120 BPM；编码器和 S8 均可控制播放。
- Click 与 Drum Pattern 是两个独立播放层，可以同时启用；Live Pad 不依赖 Pattern 开关。
- I2S `32 kHz` 采样时钟驱动内部 `96 PPQN` 时间轴，不用普通 `delay()` 推进节拍。
- 六种鼓音：Kick、Snare、Closed Hi-hat、Open Hi-hat、Clap、Rimshot。
- 4×2 实体键位、六轨 × 16 步 Pattern、A/B Variation、Fill 与 50%–75% Swing。
- 多 voice 混音；Live Pad 不会因为触发新音符而粗暴截断前一个声音。
- 网页端节拍器面板、实体键位映射、16 步编辑器、Pattern JSON 导入与导出。
- 网页 REC 叠录：边播边打，把演奏量化写入当前 A/B Pattern，而不是录制麦克风音频。
- USB Serial 双向同步、自动重连、Pattern revision 冲突处理。
- Wi-Fi SoftAP + WebSocket 双向同步；USB 与 Wi-Fi 共用 Host Protocol、设备状态和广播路径。
- 网页可调总音量与五彩灯光亮度；设备状态回读是最终真值。
- 网页显示估算电池电量、外部供电/充电状态与本次开机时长。
- 当前作品可保存到设备 NVS，重新上电后恢复 A/B/Fill、BPM、Swing、音量和亮度。
- 五套参赛预设、离线智能节奏助手、一键 Remix、Velocity 力度编辑和标准 MIDI 导出。
- 编辑模式与全屏演出模式；S7 切换 A/B 和按住 Fill 均有专属灯光反馈。
- MIDI Clock、运输控制和 GM Channel 10 语义映射；当前传输层仍是易调试的 JSON Lines。

## 系统架构

![EasyInput Beatbox 系统架构](docs/course/figures/png/03-board-host-architecture.png)

节拍与声音对实时性要求最高，因此由开发板独立完成。网页刷新、USB 收包或 LED 更新不能改变声音的触发时刻。

- **板端**：读取按键与编码器，维护 Start / Stop / Continue，运行 I2S 音频时钟、Pattern、Live Pad 与多 voice 混音。
- **电脑端**：展示状态、编辑 Pattern、控制录音武装、导入导出数据。
- **LED 与 USB**：消费时间轴事件用于显示和同步，不反过来驱动音频时序。

当前提供 **USB Serial + Web Serial** 和 **Wi-Fi SoftAP + WebSocket** 两条主机通道。两条通道共用同一套 Host Protocol、Command Dispatcher、设备状态和广播逻辑；USB 仍使用 JSON Lines，WebSocket 使用“一帧一个完整 JSON”。消息表达的是音符、运输、BPM、Pattern 和位置等领域语义，可以映射为 MIDI，但 JSON 消息本身并不是 MIDI 字节。

### v1.1 Dual Transport MVP

```text
                         EasyInput Beatbox · ESP32-S3
                                      │
       ┌──────────────────────────────┴──────────────────────────────┐
       │                     Device Core / State                      │
       │  Audio + Pattern + LED + NVS  ← 统一 Command Dispatcher      │
       └──────────────────────────────┬──────────────────────────────┘
                                      │
                         Host Protocol / Session Pool
                          hello · state · beat · ack · error
                         ┌────────────┴────────────┐
                         │                         │
              USB Serial/JTAG                 Wi-Fi SoftAP
              JSON Lines                      HTTP /ws
              1 session                       4 sessions
                         │                         │
                    Web Serial                  WebSocket
                         └────────────┬────────────┘
                                      │
                                  Web UI
```

USB 与 Wi-Fi 的命令最终都进入同一个协议队列，再由设备主循环调用现有控制层；网络回调只负责接收有界消息和排队，不直接执行音频或 NVS 操作。状态变化通过统一广播同时发送给在线 USB 和 WebSocket session，冲突策略为 Last Writer Wins。

## 硬件交互

| 操作 | 行为 |
| --- | --- |
| 旋转编码器 | NORMAL 调 BPM；VOLUME 调音量；BRIGHTNESS 调亮度 |
| 短按编码器或 S8 | Play / Stop |
| 长按编码器 ≥800 ms | NORMAL → VOLUME → BRIGHTNESS → NORMAL |
| S1 | Closed Hi-hat（GM 42） |
| S2 | Open Hi-hat（GM 46） |
| S3 | Clap（GM 39） |
| S4 | Rimshot（GM 37） |
| S5 | Kick（GM 36） |
| S6 | Snare（GM 38） |
| S7 短按 | 切换 Pattern A / B |
| S7 长按 | 按住进入 Fill，松开返回 |

VOLUME / BRIGHTNESS 模式下编码器每格调整 5；3 秒无编码器操作后自动回到 NORMAL。编码器按住旋转不改变参数，S8 与编码器按键事件保持独立。完整交互与灯效优先级见 [On-device Quick Settings](docs/on-device-quick-settings.md)。

五颗 RGB LED 用来表示拍点、重拍、运行状态和 Quick Settings 电平。麦克风目前不进入实时音频链路。

## 快速开始

### 需要准备

- [EasyInput V2.0 开发板](https://github.com/CY-CHENYUE/easyinput-board-cy)；
- 支持数据传输的 USB-C 线；
- ESP-IDF 5.5.5，目标芯片为 `esp32s3`；
- Node.js 与 pnpm；
- Chrome 或 Edge（使用网页版本时）。

课程原案例使用 ESP-IDF 5.4.1。本仓库改用 5.5.5，是为了与 EasyInput V2.0 的其他固件项目共用同一套本地编译环境，减少重复安装和环境切换。项目没有依赖 5.5.5 独有的产品功能；当前代码已在 5.5.5 下完成本地构建验证。

### 构建与烧录固件

macOS / Linux：

```bash
cd firmware
. ~/esp/esp-idf/export.sh
idf.py set-target esp32s3
idf.py build
```

Windows（PowerShell）：

```powershell
# 增量构建
powershell -ExecutionPolicy Bypass -File scripts\build_firmware.ps1

# 需要彻底重来时
powershell -ExecutionPolicy Bypass -File scripts\build_firmware.ps1 fullclean
```

`scripts/build_firmware.ps1` 会加载 EIM 安装的 ESP-IDF 环境（`C:\esp\v5.5.5\esp-idf` 与 `C:\Espressif\tools`），并把 `~/.espressif` 下的 Xtensa 工具链补进 `PATH`，因此不需要手工开 ESP-IDF 命令行。它还会把组件仓库目录指向临时目录，避免为已 vendored 的 `led_strip` 触发联网查询。

> `led_strip` 已作为本地组件放在 `firmware/components/led_strip`，因此 `firmware/main/idf_component.yml` 不再声明 `espressif/led_strip`。构建时不需要访问组件仓库。

开发板保持开机，短按一次 BOOT 并松开；电脑出现 ESP32-S3 下载端口后执行：

```bash
idf.py -p /dev/cu.usbmodem* flash
```

烧录完成后关闭开发板电源，再重新开机。端口名称会随电脑环境变化，不要把某一个 `usbmodem` 编号写死。

在 Windows 上可以用仓库自带的封装，它会配好 ESP-IDF 环境后再调用 `idf.py`：

```bash
bash scripts/idf.sh -p COM6 flash
```

`scripts/idf.sh` 存在的理由：Git Bash 会向子进程注入 `MSYSTEM`，而 `idf.py` 一旦发现这个变量就只打印一条 MSys 警告然后跳过 `main()`，表现为"命令无输出直接退出"。脚本改为经 `scripts/idf_run.py` 启动 `idf.py`，由后者在 Python 进程内删掉该变量。

### 真机验收

```bash
python scripts/verify_device.py COM6
```

脚本会通过 USB Serial 驱动板子，逐档核对 60 / 120 / 180 / 240 BPM 的实际拍点间隔，并检查 A/B、Fill、Swing、Click、Volume、灯光亮度、开机时长与 Stop，同时打印电池和供电遥测。串口写入设置了超时，设备未消费主机命令时会明确失败，不会无限等待。首阶段结束后，完整断电再上电并执行 `python scripts/verify_device.py COM6 --check-prefs`，才能确认独立音量/亮度偏好确实从 NVS 恢复。编码器长按、旋转、S8 解耦等项目仍须按 [人工验收清单](docs/on-device-quick-settings.md) 完成。

两个容易踩的坑，脚本已经处理，改动验证逻辑时要注意：

- **测速必须用 `beat` 事件帧，不能用 `state.bpm` 的 `beat` 字段。** `state` 快照只有约 2 Hz，用它推算会欠采样，把 180 BPM 测成 111 BPM。
- **测 Pattern 相关功能前必须先发 `{"t":"mode","v":1}`。** 鼓机层默认关闭，而 `sequencer_on_tick()`（其中才会调用 `pattern_poll_variation()` 应用 A/B 切换）在 `audio_click.c` 里是受 `drum_mode` 门控的。不开鼓机层时 A/B 切换会静默失效。

### 启动网页应用

回到仓库根目录：

```bash
pnpm install
pnpm dev
```

使用 Chrome 或 Edge 打开终端显示的本地地址，点击“连接设备”，并在串口授权窗口中选择 Espressif 设备。应用收到设备的 `hello` 与 `state` 后进入同步状态。

### Wi-Fi SoftAP / WebSocket

固件启动后会创建一个基于设备 MAC 后四位的热点，例如 `EasyInput-3A7F`，因此不同设备不会共用同一个 SSID。当前 MVP 使用开发测试密码 `EasyInput123!`，固件不会把密码写入日志；后续 provisioning 阶段会替换这段固定配置。

1. 给开发板供电，等待热点出现。
2. 电脑或手机连接 `EasyInput-XXXX` 热点。
3. 打开网页应用，在右上角 Wi-Fi 地址中保留或填写 `ws://192.168.4.1/ws`，点击“Wi-Fi 连接”。
4. 收到 `hello` 与 `state` 后即可使用 BPM、播放/停止、音量、亮度和其他现有协议功能。

WebSocket endpoint 是 `GET /ws`。普通消息最大 2 KB；每个 TEXT frame 必须是一个完整 JSON message。当前最多同时连接 4 个 WebSocket 客户端，USB session 独立保留。MVP 仅启用 SoftAP，不包含 BLE 配网、Wi-Fi STA、mDNS、Recovery AP、OTA、TLS/WSS 或 controller lease。

运行网页测试：

```bash
pnpm test
pnpm exec tsc --noEmit
pnpm build
```

发布前可使用统一门禁：

```bash
python scripts/release_check.py
```

### 启动桌面应用

macOS 系统 WebView 不提供 Web Serial，因此桌面版本使用 Electron 封装网页应用。

```bash
# 终端 1：启动网页开发服务器
pnpm dev

# 终端 2：启动 Electron
pnpm desktop:dev
```

也可以构建网页后直接加载：

```bash
pnpm desktop:start
```

## Pattern 与叠录

Pattern 由六条鼓轨和十六个 Step 组成。A、B 是两份完整 Pattern；Fill 是按住 S7 时临时覆盖的加花谱。

网页中的 REC 不会录制音频波形。录音武装后，实体 Pad 仍由板端立即发声，同时将 note 事件发送给网页；网页根据当前位置量化到最近的 Step，再写回当前 A/B Pattern。已有格子会保留，因此可以边播边叠加新的鼓层。

Pattern 支持 JSON 导入与导出，适合保存、分享或版本管理节奏数据。

## 为什么暂时不是 USB MIDI Class

ESP32-S3 的原生 USB PHY 同时承担烧录、Serial/JTAG 与 USB MIDI Class 需求。在当前 macOS 链路中，直接切换到 TinyUSB MIDI 会带来枚举与烧录稳定性问题。

因此本项目采用两层设计：

1. 先稳定产品语义：音符、Clock、Start / Stop / Continue、BPM、Pattern 和位置；
2. 当前用 USB Serial + JSON Lines 承载，未来满足门槛后可以替换为 USB MIDI Class 或桌面桥接。

设备管理命令不会用不存在的“标准 CC”假装实现 BPM 或 Pattern。详细决策见 [`docs/usb-midi-spike.md`](docs/usb-midi-spike.md)。

## 仓库结构

```text
easyinput-beatbox/
├── firmware/          ESP-IDF 固件
│   ├── components/    本地组件（led_strip，避免联网拉取）
│   └── main/
│       ├── board/     按键、板级常量与共享电源
│       ├── audio/     I2S、click、采样播放与混音
│       ├── seq/       时钟、Pattern 与音序器
│       ├── ui/        RGB 状态显示
│       ├── control/   Quick Settings 与统一设备参数控制
│       ├── host/      Host Protocol、session 与 USB/WebSocket transports
│       └── network/   SoftAP 与 HTTP server
├── app/               Vite + Web Serial/WebSocket 网页应用
├── desktop/           Electron 桌面封装
├── assets/samples/    鼓组采样资源
├── docs/              产品、协议与课程文档
└── scripts/           检查与辅助脚本
```

## 文档导航

- [完整制作讲义](docs/course/waytoagi-making-process.md)：从识别硬件到节拍器、鼓机、网页联动和 MIDI 语义的完整实操流程。
- [课程 PPT 分页稿](docs/course/waytoagi-ppt-outline.md)：90–120 分钟课程的页面结构和讲师口播。
- [产品合同](docs/product-contract.md)：音色、时钟、交互、连接和阶段目标。
- [主机协议](docs/host-protocol.md)：USB Serial JSON Lines 消息与同步规则。
- [MIDI 语义](docs/midi-protocol.md)：Clock、运输控制、GM Channel 10 与设备管理命令。
- [USB MIDI 可行性记录](docs/usb-midi-spike.md)：为什么当前保留 Serial，以及替换运输层需要满足的门槛。
- [发布检查清单](docs/release-checklist.md)：自动门禁、真机协议、实体交互和一小时稳定性验收。

## 开发与验收

```bash
python scripts/release_check.py

# 可选：连接真机执行一小时稳定性测试
python scripts/soak_test.py COM6 --hours 1
```

Quick Settings 基线已完成 23 / 23 项协议真机验证和断电 NVS 恢复验证。
后续固件修改仍必须重新执行 [发布检查清单](docs/release-checklist.md)；静态检查不能替代
发声、灯光、按键、USB 插拔和长时间漂移的真实硬件验收。

v1.1 的新增网络路径仍需重点人工验收：热点 SSID 唯一性、手机/电脑连接、WebSocket 单通道命令、USB ↔ Wi-Fi 双向状态同步，以及 Wi-Fi 流量下 240 BPM 的无 reset、无明显漂移和无音频卡顿。

v1.1 的新增网络路径仍需重点人工验收：热点 SSID 唯一性、手机/电脑连接、WebSocket 单通道命令、USB ↔ Wi-Fi 双向状态同步，以及 Wi-Fi 流量下 240 BPM 的无 reset、无明显漂移和无音频卡顿。

## AI / Agent 协作

项目把两类知识分开维护：上游 [easyinput-board-cy](https://github.com/CY-CHENYUE/easyinput-board-cy) 描述引脚、电源、信号方向和安全边界等不可随意改变的板级事实；本仓库的 Beatbox 产品约定描述键位、节拍、Pattern 与协议等产品行为。

```bash
./scripts/setup_skills.sh
```

修改硬件脚位、BOOT、GPIO8 或外设代码前，应先核对上游开发板资料；修改键位、BPM、Pattern 或协议时，以 Beatbox 产品约定为准。两个仓库分别维护各自的代码与授权条款。

## 许可

本项目代码采用 [MIT License](LICENSE) 开源。

仓库中来自第三方的图标、音频采样及其他素材，继续遵循其所在目录中标注的原始许可条款。
