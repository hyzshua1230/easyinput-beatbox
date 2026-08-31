# EasyInput Beatbox · Code Wiki

> 基于 EasyInput V2.0 与 ESP32-S3 的独立节拍器 / 鼓机。板端负责稳定走拍、实时发声和现场演奏；电脑端负责可视化、Pattern 编辑、叠录与同步。

---

## 目录

1. [项目概述](#1-项目概述)
2. [项目整体架构](#2-项目整体架构)
3. [仓库结构](#3-仓库结构)
4. [主要模块职责](#4-主要模块职责)
5. [关键类与函数说明](#5-关键类与函数说明)
6. [关键数据结构](#6-关键数据结构)
7. [协议规范](#7-协议规范)
8. [依赖关系](#8-依赖关系)
9. [项目运行方式](#9-项目运行方式)

---

## 1. 项目概述

EasyInput Beatbox 是一个软硬件结合的鼓机 / 节拍器系统。它**不是**一个把按键事件发给电脑才发声的控制器，也**不是**浏览器里的节拍器网页。拔掉电脑后，开发板仍能独立完成节拍调度、声音播放、灯光反馈和 Live Pad 演奏；连接电脑后，网页或桌面应用会成为它的可视化编辑器。

### 设计原则

- **板端是音频主时钟**：节拍与声音对实时性要求最高，由开发板独立完成。网页刷新、USB 收包或 LED 更新不能改变声音的触发时刻。
- **电脑端是可视化器**：展示状态、编辑 Pattern、控制录音武装、导入导出数据。
- **LED 与 USB 消费时间轴事件**用于显示和同步，不反过来驱动音频时序。
- **领域语义优先于传输字节**：消息表达的是音符、运输、BPM、Pattern 和位置等领域语义，可映射为 MIDI，但 JSON 消息本身不是 MIDI 字节。

### 阶段目标

| 阶段 | 目标 | 可验收结果 |
| --- | --- | --- |
| P0 | 安全上电与第一声 click | RGB 点亮，扬声器播放短 click |
| P1 | 独立节拍器 | 编码器调 BPM，按键启停，灯光与声音同步 |
| P2 | 鼓机与音序器 | 六种鼓音、八键演奏、16 步、A/B、Fill、Swing |
| P3 | 电脑联动 | Pattern 编辑、状态同步、网页 REC 叠录与 MIDI 语义映射 |

### 核心能力

- 60–240 BPM 独立节拍器（默认 120 BPM），编码器与 S8 均可控制播放。
- Click 与 Drum Pattern 是两个独立播放层，可同时启用；Live Pad 不依赖 Pattern 开关。
- I2S `32 kHz` 采样时钟驱动内部 **96 PPQN** 时间轴，不用普通 `delay()` 推进节拍。
- 六种鼓音：Kick、Snare、Closed Hi-hat、Open Hi-hat、Clap、Rimshot。
- 4×2 实体键位、六轨 × 16 步 Pattern、A/B Variation、Fill 与 50%–75% Swing。
- 多 voice 混音；Live Pad 不会因触发新音符而粗暴截断前一个声音。
- 网页端 16 步编辑器、Pattern JSON 导入导出、REC 叠录（量化写入 A/B Pattern）。
- USB Serial 双向同步、自动重连、Pattern revision 冲突处理。
- MIDI Clock、运输控制和 GM Channel 10 语义映射（传输层当前为 JSON Lines）。

---

## 2. 项目整体架构

### 2.1 系统分层

```
┌─────────────────────────────────────────────────────────┐
│                    电脑端（可视化 / 编辑）                 │
│  ┌───────────────┐   ┌──────────────────────────────┐   │
│  │  桌面应用      │   │  网页应用 (Vite + TS)          │   │
│  │  (Electron)   │──▶│  main.ts · device-store.ts    │   │
│  │  main.mjs     │   │  link.ts · protocol.ts        │   │
│  └───────────────┘   │  pattern.ts · midi-adapter.ts │   │
│                       └──────────────┬───────────────┘   │
│                                      │ Web Serial API     │
└──────────────────────────────────────┼───────────────────┘
                                       │ USB Serial (JSON Lines, v2)
┌──────────────────────────────────────┼───────────────────┐
│                    板端（实时主时钟）    │ ESP32-S3           │
│                       ┌──────────────▼───────────────┐    │
│  board/ ───────────▶ │         main.c 主循环         │    │
│  (按键/编码器/电源)    │  app_main() 轮询 + 事件分发    │    │
│                       └──┬──────────┬──────────┬─────┘    │
│         ┌────────────────┘          │          │         │
│  ┌──────▼──────┐  ┌──────────────┐ │  ┌───────▼───────┐  │
│  │ audio/      │  │ seq/         │ │  │ host/         │  │
│  │ I2S 32kHz   │  │ 时钟·Pattern │ │  │ USB Serial    │  │
│  │ 12-voice    │◀─│ 音序器·tempo │ │  │ JSON 编解码   │  │
│  │ 混音引擎    │  │ 96 PPQN      │ │  │ handler 回调   │  │
│  └──────┬──────┘  └──────────────┘ │  └───────────────┘  │
│         │                            │                     │
│  ┌──────▼──────┐              ┌──────▼──────┐              │
│  │ ui/         │              │ components/ │              │
│  │ 5x WS2812  │              │ led_strip   │              │
│  │ 五色流光    │              │ (本地组件)  │              │
│  └─────────────┘              └─────────────┘              │
└─────────────────────────────────────────────────────────────┘
```

### 2.2 时钟合同

板端永远是音频主时钟，主机不得驱动发声时基。所有时序由 I2S 采样时钟派生。

| 域 | 分辨率 | 说明 |
| --- | --- | --- |
| 板端内部 | **96 PPQN** | 音频采样时钟派生；唯一实时主时钟 |
| 对外 MIDI Clock | **24 PPQN** | 1 MIDI Clock = 4 内部 tick |
| 16 分音符 | 24 内部 tick | 1 MIDI Beat (SPP) = 6 MIDI Clock = 24 tick |
| 四分音符 | 96 内部 tick | 节拍器 accent 周期 |
| 一小节 (4/4) | 384 内部 tick | 16 步 × 24 tick |

> 常量统一定义在 [clock.h](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/seq/clock.h)（固件）和 [protocol.ts](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/protocol.ts)（网页），两者保持一致。

### 2.3 双向数据流

**板端 → 电脑端**：设备主动发送 `hello`（身份能力）、`state`（状态快照约 2Hz）、`position`/`beat`（播放位置）、`note`（实时打击回显）、`key`（物理键反馈）、`pattern`（Pattern 数据）、`start`/`continue`/`stop`（运输变化）、`ack`/`error`（命令确认）。

**电脑端 → 板端**：主机发送 `start`/`continue`/`stop`（运输）、`bpm`/`swing`/`variation`/`fill`（参数）、`note`（Live Pad）、`click`/`mode`/`volume`（开关与音量）、`pattern_get`/`pattern_set`（Pattern 读写）、`save`/`record`/`ping`（管理与同步）。

---

## 3. 仓库结构

```
easyinput-beatbox/
├── firmware/              ESP-IDF 固件（C/C++）
│   ├── CMakeLists.txt      顶层 cmake，声明 project
│   ├── sdkconfig.defaults  ESP-IDF 默认配置
│   ├── components/
│   │   └── led_strip/      本地 LED 组件（避免联网拉取）
│   └── main/
│       ├── CMakeLists.txt  注册源文件、include 路径、依赖与嵌入采样
│       ├── main.c          程序入口 app_main()
│       ├── board/          按键、板级常量、共享电源
│       ├── audio/          I2S、click、采样播放与多 voice 混音
│       │   └── samples/    嵌入式 .raw 鼓采样
│       ├── seq/            时钟、Pattern、音序器、tempo
│       ├── ui/             RGB 状态显示（5×WS2812）
│       └── host/           USB Serial 主机协议（JSON Lines）
├── app/                    Vite + Web Serial 网页应用（TypeScript）
│   ├── src/
│   │   ├── main.ts         应用入口与 UI 渲染
│   │   ├── device-store.ts 设备连接状态管理
│   │   ├── link.ts         Web Serial 链路层
│   │   ├── protocol.ts     主机协议消息编解码
│   │   ├── pattern.ts      Pattern 数据结构与编辑逻辑
│   │   ├── pattern-io.ts   Pattern JSON 导入导出
│   │   ├── midi-adapter.ts MIDI 语义适配层
│   │   ├── drum-icons.ts   鼓音图标映射
│   │   └── styles.css      样式
│   ├── index.html
│   ├── vite.config.ts / tsconfig.json / vitest.config.ts
│   └── package.json
├── desktop/                Electron 桌面封装
│   ├── main.mjs            Electron 主进程
│   ├── dev-runner.mjs      开发运行器
│   └── package.json
├── assets/samples/         鼓组采样资源（.wav 源 + TR-707）
├── docs/                   产品、协议与课程文档
└── scripts/                检查与辅助脚本
```

这是一个 **pnpm monorepo**，工作区包含 `app` 和 `desktop` 两个包（见 [pnpm-workspace.yaml](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/pnpm-workspace.yaml)）。固件是独立的 ESP-IDF 工程。

---

## 4. 主要模块职责

### 4.1 固件模块（firmware）

固件运行在 ESP32-S3 上，是整个系统的实时核心。

#### main.c — 主程序入口

[main.c](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/main.c) 定义 `app_main()`，负责初始化所有子系统并运行主轮询循环。

**职责**：
- 初始化按键、电源、Pattern、主机链路、LED、音频引擎、tempo（[L290-L335](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/main.c#L290-L335)）
- 注册主机协议回调函数表 `host_link_handlers_t`（[L297-L312](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/main.c#L297-L312)）
- 主循环：轮询按键 → 应用编码器 BPM → 处理 S8/编码器按压启停 → 处理 Pad → 轮询主机 RX → 渲染音频节拍事件 → 更新 LED → 定时上报状态/心跳（[L341-L391](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/main.c#L341-L391)）
- 运输控制 `transport_set()`：协调 tempo、audio click、host link 与状态上报（[L68-L113](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/main.c#L68-L113)）
- Pad 处理 `handle_pads()`：6 个鼓音触发、S7 长按 Fill / 短按 A/B 切换、录音武装时锁定 S7/S8（[L216-L288](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/main.c#L216-L288)）

#### audio/ — 音频引擎

[audio_click.c](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/audio/audio_click.c) 是连续的、采样时钟驱动的 I2S 渲染器，是整个项目最核心、最复杂的模块。

**职责**：
- 在独立 FreeRTOS 任务 `audio_task`（[L353-L498](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/audio/audio_click.c#L353-L498)）中以 32 kHz / 128 帧块持续渲染音频
- 从 I2S 采样游标派生 96 PPQN 内部时间轴，计算每 tick 的采样间隔（`tick_interval_q32`，[L151-L156](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/audio/audio_click.c#L151-L156)）
- **多 voice 混音**：12 路 voice 池，支持鼓机 choke 规则（同乐器重触发替换尾音、CHH/OHH 互相 choke，[L286-L317](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/audio/audio_click.c#L286-L317)）
- 在每个 tick 调用 `sequencer_on_tick()` 触发 Pattern 音符，并在四分拍触发节拍器 click（[L416-L455](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/audio/audio_click.c#L416-L455)）
- 通过 FreeRTOS 队列接收 Live Pad / 主机触发的音符请求，通过队列向主任务发送节拍事件
- click 音色由 `synthesize_clave()` 实时合成（正弦体 + 噪声攻击，[L123-L149](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/audio/audio_click.c#L123-L149)）
- 鼓采样以 `.raw` 文件通过 `EMBED_FILES` 嵌入固件（见 [CMakeLists.txt](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/CMakeLists.txt)），通过 `_binary_*_start/end` 符号引用（[L34-L45](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/audio/audio_click.c#L34-L45)）
- 各乐器相对电平 `voice_level_q7()` 防止 hats 盖住 kick/snare（[L262-L284](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/audio/audio_click.c#L262-L284)）
- 软限幅器 `limit_sample()` 防止混音削波（[L324-L334](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/audio/audio_click.c#L324-L334)）

#### seq/ — 时钟、Pattern 与音序器

- [clock.h](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/seq/clock.h)：全局时间轴常量与内联工具函数（PPQN、步数、bank 数、音符编号、BPM/Swing 钳制、轨↔音符映射）
- [tempo.c](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/seq/tempo.c)：**仅存储产品运输状态**（BPM、running 标志），实际时序由 audio_click.c 派生
- [pattern.c](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/seq/pattern.c)：Pattern 数据管理——3 个 bank（A/B/Fill）、修订号、Swing、A/B 变化请求（量化到 16 分边界生效，`pattern_poll_variation`）、hex 编解码、默认 groove
- [sequencer.c](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/seq/sequencer.c)：音序器核心——在每个 96 PPQN tick 上匹配 step，遍历 6 轨 Pattern，对奇数 step 应用 Swing 延迟，触发对应音符（[L13-L38](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/seq/sequencer.c#L13-L38)）。**实时安全**：无 malloc、无阻塞、无 USB I/O。

#### board/ — 板级驱动

- [board_pins.h](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/board/board_pins.h)：EasyInput V2.0 引脚常量（S1–S8、编码器 A/B/press、GPIO8 电源、WS2812、I2S 扬声器、MIC）。**唯一真相来源是上游 board-contract.json，不得随意改 GPIO**。
- [board_keys.c](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/board/board_keys.c)：8 个按键 GPIO 读取（低电平有效）+ EC11 编码器 PCNT 4X 硬件正交解码（4 counts/detent）+ 按压去抖（25ms）
- [board_power.c](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/board/board_power.c)：GPIO8 共享外设电源轨（WS2812/MIC/SPK）的使能与关闭，必须在 LED/I2S 初始化前调用

#### host/ — 主机协议

[host_link.c](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/host/host_link.c) 通过 USB-Serial/JTAG 承载领域事件，帧格式为换行分隔的 UTF-8 JSON（protocol v2）。

**职责**：
- `host_link_init()`：将 stdin 设为非阻塞模式，发送初始 `hello`（[L99-L112](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/host/host_link.c#L99-L112)）
- 各 `host_link_send_*()`：用 `snprintf` + `printf` 组装并发送 JSON 帧（hello/state/beat/position/note/key/pattern_dump/ack/error/transport）
- `host_link_poll_rx()`：非阻塞读取 stdin，按 `\n` 拆行，用轻量字符串解析（`extract_quoted_type`/`extract_int_field`/`extract_quoted_field`，**不依赖 cJSON**）分发到 handler 回调（[L365-L403](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/host/host_link.c#L365-L403)）
- `handle_line()`：按 `t` 字段路由到对应 handler（[L233-L363](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/host/host_link.c#L233-L363)）

#### ui/ — LED 状态显示

[led_status.c](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/ui/led_status.c) 驱动 5 颗 WS2812，通过 RMT 协议。

**职责**：
- 五色流光（绿松石/天蓝/紫/品红/琥珀），高光沿 0→4→0 路径移动，二次衰减 + smoothstep 平滑过渡（[L140-L214](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/ui/led_status.c#L140-L214)）
- 重拍（accent）更强高光 + 余晖 wash
- BPM 预览：编码器转动后 450ms 内按速度点亮 1–5 颗 LED（[L146-L159](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/ui/led_status.c#L146-L159)）
- 停止态：微弱冷蓝（hue 220）表示"就绪"而非"关闭"（[L162-L170](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/ui/led_status.c#L162-L170)）

#### components/led_strip/

第三方 Espressif LED 组件，已 vendored 到本地以避免联网拉取。提供 WS2812 的 RMT/SPI 驱动 API。详见 [components/led_strip/README.md](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/components/led_strip/README.md)。

---

### 4.2 网页应用模块（app）

网页应用是 TypeScript 单页应用，无框架依赖（原生 DOM），使用 Vite 构建、Vitest 测试。

#### main.ts — 应用入口与 UI 渲染

[main.ts](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/main.ts) 负责全部 UI 渲染与用户交互。

**职责**：
- 渲染整个 Beatbox 网页 UI：连接按钮、节拍器面板、鼓机面板、16 步 Pattern 编辑器、导入/导出/清空轨道（[L64-L242](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/main.ts#L64-L242)）
- 初始化 4×2 实体按键网格、16 步序列网格、轨道标签（[L244-L299](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/main.ts#L244-L299)）
- 订阅 `BeatboxLink` 状态变化，每帧渲染：连接状态、BPM、播放位置 playhead 高亮、Pattern 网格、按键闪烁
- `recordHit()`：REC 叠录时按设备当前 step 量化写入 A/B Pattern（[L426-L467](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/main.ts#L426-L467)）
- 绑定所有控件事件：BPM 输入、Play/Stop、A/B 切换、Fill、Swing、Click、Mode、Volume、Pattern 编辑、导入/导出

#### device-store.ts — 设备状态管理

[device-store.ts](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/device-store.ts) 是纯函数式的状态归约层（Redux 风格 reducer）。

**职责**：
- 定义 `DeviceState` 类型：连接状态、协议版本、能力、BPM、播放位置、Pattern、音量、按键状态、draft 标志等（[L33-L65](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/device-store.ts#L33-L65)）
- `reduceHostMessage()`：解析 `hello/state/beat/position/pattern/pattern_dump/ack/error/note/key` 等协议消息并归约状态（[L124-L252](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/device-store.ts#L124-L252)）
- **draft 机制**：用户编辑 BPM/Volume/Pattern 时设置 draft 标志，期间忽略设备回传的同字段值，避免输入抖动；超时后清除（[L141-L166](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/device-store.ts#L141-L166)）
- **Pattern 同步**：用户编辑时（`patternDirty`）保留本地 draft，否则镜像设备（[L101-L122](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/device-store.ts#L101-L122)）

#### link.ts — Web Serial 链路层

[link.ts](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/link.ts) 封装 `BeatboxLink` 类，管理 Web Serial 连接的全生命周期。

**职责**：
- `connect()`：检查浏览器串口支持，启动自动重连定时器，尝试已授权端口（[L59-L65](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/link.ts#L59-L65)）
- `requestPort()`：弹出串口授权窗口，过滤 Espressif VID `0x303a`（[L67-L76](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/link.ts#L67-L76)）
- 自动重连：1.5s 间隔轮询已授权端口（`tryExistingPorts`，[L89-L121](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/link.ts#L89-L121)）
- `readLoop()`：按 `\n` 拆 JSON Lines，调用 `reduceHostLine()`；断开时自动触发重连（[L223-L251](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/link.ts#L223-L251)）
- `writeLine()`：编码写入，失败时标记断开并重连（[L257-L267](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/link.ts#L257-L267)）
- **stale 监视**：4s 无更新则标记 `sync: "stale"`（[L168-L176](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/link.ts#L168-L176)）
- 各 `send*()` 命令方法：start/continue/stop/bpm/swing/variation/fill/note/click/mode/volume/record/pattern_get/pattern_set/save
- Pattern 提交节流：`setLocalPattern()` 延迟 180ms 合并提交，避免连续编辑时刷屏（[L338-L369](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/link.ts#L338-L369)）
- 订阅模式：`subscribe()` 返回取消订阅函数，立即触发一次当前状态（[L44-L48](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/link.ts#L44-L48)）

#### protocol.ts — 主机协议消息编解码

[protocol.ts](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/protocol.ts) 是共享的协议 v2 类型与工具函数。

**职责**：
- 常量：BPM/Swing/Volume 范围、STEPS=16、TRACKS=6、PPQN、tick 换算、音符编号、轨标签（[L3-L34](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/protocol.ts#L3-L34)）
- `HostInbound` 联合类型：所有设备→主机消息的类型化定义（[L38-L66](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/protocol.ts#L38-L66)）
- `parseHostLine()`：解析 JSON Lines，校验 `t` 字段（[L80-L91](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/protocol.ts#L80-L91)）
- `encodePatternHex()` / `decodePatternHex()`：6 轨 × 16 步 velocity（0–127）↔ 192 字符 hex（[L93-L119](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/protocol.ts#L93-L119)）
- 钳制函数：`clampBpm` / `clampSwing` / `clampVolume`

#### pattern.ts — Pattern 数据结构与编辑逻辑

[pattern.ts](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/pattern.ts) 定义 Pattern 的不可变数据操作。

**职责**：
- `PatternBanks` 类型：a/b/fill 三个 bank + revision（[L9-L14](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/pattern.ts#L9-L14)）
- `PatternDraft` 类型：带 dirty/conflict 标志（[L16-L19](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/pattern.ts#L16-L19)）
- 编辑操作（均返回新数组，不可变）：`toggleStep`（开关）、`overdubStep`（叠录写入不清除）、`setStepVelocity`、`clearTrack`、`clearPattern`、`copyPattern`（[L61-L107](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/pattern.ts#L61-L107)）
- `banksFromDump()`：从 pattern_dump 消息解码三个 bank（[L43-L54](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/pattern.ts#L43-L54)）

#### midi-adapter.ts — MIDI 语义适配层

[midi-adapter.ts](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/midi-adapter.ts) 是传输中立的纯函数库，将领域事件与标准 MIDI 字节双向转换。

**职责**：
- `DomainEvent` 类型：start/continue/stop/clock/spp/noteOn/noteOff（[L27-L34](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/midi-adapter.ts#L27-L34)）
- `encodeDomainEvent()`：领域事件 → MIDI 字节（Clock 0xF8 / Start 0xFA / Continue 0xFB / Stop 0xFC / SPP 0xF2 / Ch.10 Note On 0x99）（[L63-L84](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/midi-adapter.ts#L63-L84)）
- `decodeMidiMessage()`：MIDI 字节 → 领域事件（[L86-L106](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/midi-adapter.ts#L86-L106)）
- tick↔clock 换算、SPP↔step 换算
- **不依赖 Web Serial / WebMIDI 传输实现**，仅做语义编解码

#### pattern-io.ts — Pattern JSON 导入导出

[pattern-io.ts](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/pattern-io.ts) 负责 Pattern 文件的序列化与下载。

**职责**：
- 定义 Pattern 文件格式（`format: "easyinput-beatbox-pattern"`, `v: 1`，含 bpm/swing/a/b/fill hex）
- `exportPatternFile()` / `patternFileToJson()`：导出
- `parsePatternFile()`：导入校验（格式、版本、字段完整性、hex 有效性），返回 `{ok, file, banks}` 或 `{ok: false, error}`（[L35-L74](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/pattern-io.ts#L35-L74)）
- `downloadTextFile()`：Blob 下载

#### drum-icons.ts — 鼓音图标映射

[drum-icons.ts](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/drum-icons.ts) 将鼓音映射为 SVG 字符串，图标来自 oclero/qlementine-icons（MIT）。

---

### 4.3 桌面应用模块（desktop）

[main.mjs](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/desktop/main.mjs) 是 Electron 主进程封装。

**为什么需要桌面版**：macOS 系统 WebView 不提供 Web Serial，因此用 Electron 封装网页应用以获得串口能力。

**职责**：
- `wireSerialPermissions()`：授予 `serial` 权限，自动选择 Espressif VID `0x303a` 设备（[L13-L33](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/desktop/main.mjs#L13-L33)）
- `loadRenderer()`：开发模式轮询等待 `http://127.0.0.1:5173`（最多 60 次），发布模式加载 `app/dist/index.html`（[L35-L52](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/desktop/main.mjs#L35-L52)）
- 创建固定尺寸 BrowserWindow（1140×710，不可缩放），macOS 使用 `hiddenInset` 标题栏（[L54-L110](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/desktop/main.mjs#L54-L110)）
- 注入 `electron-shell` CSS 类用于样式适配

[dev-runner.mjs](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/desktop/dev-runner.mjs) 是一次性开发运行器：复用或启动 Vite，等待就绪后启动 Electron（[L50-L91](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/desktop/dev-runner.mjs#L50-L91)）。

---

### 4.4 脚本模块（scripts）

| 脚本 | 用途 |
| --- | --- |
| [verify_device.py](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/scripts/verify_device.py) | 真机验收：通过 USB Serial 驱动板子，逐档核对 60/120/180/240 BPM 实际拍点间隔，并检查 A/B、Fill、Swing、Click、Volume、Live Pad 与 Stop。**关键**：必须从 `beat` 事件帧测速（state 快照仅 2Hz 会欠采样）；测 Pattern 前必须先发 `{"t":"mode","v":1}` |
| [build_firmware.ps1](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/scripts/build_firmware.ps1) | Windows 固件构建封装：加载 EIM 安装的 ESP-IDF 环境，补全 Xtensa 工具链，避免联网查询 |
| [idf.sh](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/scripts/idf.sh) + [idf_run.py](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/scripts/idf_run.py) | 在 Python 进程内删除 `MSYSTEM` 变量再调用 `idf.py`，绕过 Git Bash 的 MSys 警告跳过问题 |
| [check_board_baseline.sh](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/scripts/check_board_baseline.sh) | 板级基线检查 |
| [check_drum_samples.py](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/scripts/check_drum_samples.py) | 鼓采样检查 |
| [check_timing_model.py](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/scripts/check_timing_model.py) | 时钟模型检查 |
| [setup_skills.sh](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/scripts/setup_skills.sh) | AI/Agent 协作 skills 配置 |

---

## 5. 关键类与函数说明

### 5.1 固件关键函数

#### main.c

| 函数 | 签名 | 说明 |
| --- | --- | --- |
| `app_main` | `void app_main(void)` | 程序入口，初始化全部子系统，注册 handler，运行主轮询循环 |
| `transport_set` | `static void transport_set(bool running, bool restart, bool from_host)` | 运输控制中枢：协调 tempo/audio/host，Start 归零、Continue 保留、Stop 停止 |
| `handle_pads` | `static void handle_pads(const board_input_snapshot_t *in)` | Pad 处理：6 鼓音触发、S7 长按 Fill / 短按 A/B、录音武装锁定 |
| `render_event` | `static void render_event(const audio_beat_event_t *event, int64_t now_us)` | 渲染节拍事件：更新 LED + 上报 host beat/position |
| `send_status` | `static void send_status(void)` | 定时上报完整状态快照 |

#### audio_click.c

| 函数 | 签名 | 说明 |
| --- | --- | --- |
| `audio_click_init` | `esp_err_t audio_click_init(void)` | 初始化 I2S 通道、合成 click、创建队列、启动音频任务 |
| `audio_task` | `static void audio_task(void *argument)` | 采样时钟渲染主循环：96 PPQN 派生、sequencer 触发、voice 混音、I2S 写入 |
| `tick_interval_q32` | `static uint64_t tick_interval_q32(uint16_t bpm)` | 计算每 tick 的采样数（Q32 定点）：`SAMPLE_RATE*60/(bpm*96)` |
| `sequencer_on_tick` | `void sequencer_on_tick(uint16_t tick_in_bar)` | 音序器 tick 回调（实时安全，由 audio_task 同 tick 调用） |
| `start_voice` | `static void start_voice(voices, kind, velocity, age)` | 启动 voice，应用 choke 规则（同乐器/CHH↔OHH 互掐） |
| `allocate_voice` | `static audio_voice_t *allocate_voice(voices, age)` | 分配 voice 槽位：优先空闲，否则替换最旧 |
| `audio_click_play_note` | `esp_err_t audio_click_play_note(uint8_t note, uint8_t velocity)` | Live Pad / 主机触发音符（经队列投递到音频任务） |
| `audio_click_poll_beat` | `bool audio_click_poll_beat(audio_beat_event_t *event)` | 主任务非阻塞读取节拍事件用于 LED/host 可视化 |
| `synthesize_clave` | `static void synthesize_clave(dest, frames, hz, amp)` | 实时合成 click 音色（正弦体 + 噪声攻击 + 包络） |

#### pattern.c

| 函数 | 签名 | 说明 |
| --- | --- | --- |
| `pattern_init` | `esp_err_t pattern_init(void)` | 初始化 3 bank，加载默认 groove |
| `pattern_active_bank` | `const pattern_bank_t *pattern_active_bank(void)` | 返回当前激活 bank（Fill 优先，否则 A/B） |
| `pattern_set_bank` | `esp_err_t pattern_set_bank(bank, rev, bytes)` | 写入单 bank（最后写入者生效，rev 自增） |
| `pattern_request_variation` | `void pattern_request_variation(uint8_t var)` | 请求 A/B 切换（量化到下一 16 分边界） |
| `pattern_poll_variation` | `void pattern_poll_variation(uint16_t tick)` | 在 16 分网格边界应用待定 A/B 变化 |
| `pattern_encode_hex` / `pattern_decode_hex` | — | 96 字节 velocity ↔ 192 字符 hex |
| `pattern_load_default` | `void pattern_load_default(void)` | 种入默认 house groove（A）+ 稀疏 B + Fill |

#### host_link.c

| 函数 | 签名 | 说明 |
| --- | --- | --- |
| `host_link_init` | `esp_err_t host_link_init(void)` | stdin 非阻塞化，发送 hello |
| `host_link_poll_rx` | `void host_link_poll_rx(void)` | 非阻塞读 stdin，拆行，分发到 handler |
| `handle_line` | `static void handle_line(const char *line)` | 按 `t` 路由消息到回调 |
| `host_link_send_status` | `void host_link_send_status(...)` | 发送完整 state 快照 |
| `host_link_send_pattern_dump` | `void host_link_send_pattern_dump(void)` | 逐 bank 发送 Pattern（避免长行截断） |

#### board_keys.c

| 函数 | 签名 | 说明 |
| --- | --- | --- |
| `board_keys_init` | `esp_err_t board_keys_init(void)` | 配置 8 按键 + 编码器 GPIO，初始化 PCNT |
| `board_keys_poll` | `esp_err_t board_keys_poll(board_input_snapshot_t *out)` | 读取按键态 + 编码器 detent 增量 + 编码器/S8 独立事件 |
| `encoder_pcnt_init` | `static esp_err_t encoder_pcnt_init(void)` | EC11 4X 硬件正交解码（4 counts/detent） |

#### sequencer.c

| 函数 | 签名 | 说明 |
| --- | --- | --- |
| `sequencer_init` | `esp_err_t sequencer_init(sequencer_note_fn note_cb)` | 注册音符回调 |
| `sequencer_on_tick` | `void sequencer_on_tick(uint16_t tick_in_bar)` | tick 匹配 step + Swing 延迟 + 遍历 6 轨触发音符 |

#### led_status.c

| 函数 | 签名 | 说明 |
| --- | --- | --- |
| `led_status_update` | `esp_err_t led_status_update(now_us, bpm, running)` | 按 Fill、A/B、Quick Settings、BPM、Beat/Idle 优先级渲染灯效 |
| `led_status_on_beat` | `void led_status_on_beat(step, accent, now_us)` | 记录拍点用于高光跟随 |
| `led_status_show_tempo` | `void led_status_show_tempo(bpm, now_us)` | 触发 BPM 预览 450ms |
| `led_status_show_setting` | `void led_status_show_setting(type, percent, now_us)` | 显示 5 颗 RGB 音量/亮度电平 |

#### quick_settings.c

| 函数 | 签名 | 说明 |
| --- | --- | --- |
| `quick_settings_cycle` | `quick_settings_mode_t quick_settings_cycle(now_us)` | 长按循环 NORMAL / VOLUME / BRIGHTNESS |
| `quick_settings_rotate` | `bool quick_settings_rotate(delta, now_us)` | 设置模式消费旋转并刷新超时 |
| `quick_settings_touch` | `void quick_settings_touch(now_us)` | 设置模式下由编码器短按刷新超时 |
| `quick_settings_update` | `bool quick_settings_update(now_us)` | 3 秒无操作回到 NORMAL |

---

### 5.2 网页应用关键类与函数

#### BeatboxLink 类（link.ts）

| 方法 | 说明 |
| --- | --- |
| `connect()` | 启动自动重连，尝试已授权串口 |
| `requestPort()` | 弹出授权窗口，过滤 Espressif VID |
| `disconnect()` | 用户主动断开，停止重连 |
| `subscribe(fn)` | 订阅状态变化，立即触发一次，返回取消订阅函数 |
| `readLoop(reader, port)` | 按 `\n` 拆 JSON Lines，断开自动重连 |
| `writeLine(line)` | 编码写入，失败标记断开 |
| `sendBpm/Volume(v)` | 设置 draft + 发送 + 400ms 后清除 draft |
| `sendStart/Stop/Continue()` | 运输命令 |
| `sendNote(n, v)` | Live Pad 触发 |
| `setLocalPattern(pattern, bank)` | 本地编辑 + 180ms 节流提交 |
| `commitPatternBank(bank)` | 推送单 bank pattern_set |
| `requestPattern()` | 请求 pattern_get |

#### device-store.ts 纯函数

| 函数 | 说明 |
| --- | --- |
| `createInitialState()` | 创建初始断开状态 |
| `reduceHostMessage(state, msg)` | 归约单条协议消息 → 新状态 |
| `reduceHostLine(state, line)` | 解析 + 归约一行 JSON |
| `markConnecting/Disconnected(state)` | 标记连接/断开 |
| `applyLocalBpmDraft/VolumeDraft(state, v)` | 设置本地 draft |
| `applyLocalPattern(state, pattern)` | 标记 Pattern dirty |
| `applyPatternBank(state, bank, rev, hex)` | 应用单 bank（dirty 时保留 draft） |

#### protocol.ts 纯函数

| 函数 | 说明 |
| --- | --- |
| `parseHostLine(line)` | JSON Lines 解析 + 校验 |
| `encodePatternHex(tracks)` | 6×16 velocity → 192 hex |
| `decodePatternHex(hex)` | 192 hex → 6×16 velocity |
| `clampBpm/Swing/Volume(v)` | 范围钳制 |

#### midi-adapter.ts 纯函数

| 函数 | 说明 |
| --- | --- |
| `encodeDomainEvent(event)` | 领域事件 → MIDI 字节 |
| `decodeMidiMessage(bytes)` | MIDI 字节 → 领域事件 |
| `midiClocksFromInternalTicks(ticks)` | 内部 tick → MIDI clock（÷4） |
| `sppFromStep(bar, step)` | 位置 → SPP（14-bit MIDI Beat） |
| `stepFromSpp(midiBeat)` | SPP → {bar, step} |

#### pattern.ts 纯函数

| 函数 | 说明 |
| --- | --- |
| `toggleStep(tracks, track, step, vel)` | 开关一个 step |
| `overdubStep(tracks, track, step, vel)` | 叠录写入（不清除其他） |
| `clearTrack/clearPattern(tracks)` | 清除 |
| `banksFromDump(msg)` | pattern_dump → PatternBanks |

---

## 6. 关键数据结构

### 6.1 Pattern 数据结构

Pattern 是鼓机的核心数据。**固件与网页两端定义一致**：

```
6 轨 × 16 步 = 96 字节 velocity（每字节 0=关, 1..127=开）
按轨串联：Kick / Snare / CHH / OHH / Clap / Rim
编码为 192 字符 hex 字符串传输
```

**固件**（[pattern.h](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/seq/pattern.h#L15-L17)）：
```c
typedef struct {
    uint8_t vel[BEATBOX_TRACK_COUNT][BEATBOX_STEPS_PER_BAR];  // [6][16]
} pattern_bank_t;
// 3 个 bank: s_banks[0]=A, [1]=B, [2]=Fill
```

**网页**（[pattern.ts](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/pattern.ts#L9-L14)）：
```ts
type PatternBanks = {
  a: number[][];      // [6][16]
  b: number[][];
  fill: number[][];
  revision: number;
};
```

### 6.2 音频事件结构

```c
// audio_beat_event_t（audio_click.h）
typedef struct {
    uint8_t step;         // 0..15 网格步
    uint8_t beat_in_bar;   // 0..3 四分拍
    uint16_t tick;         // 0..383 小节内 96 PPQN 位置
    uint32_t bar;
    bool accent;           // 重拍
    bool is_quarter;        // 四分音符边界
    bool is_step;           // 16 分网格边界（playhead）
    uint64_t sample_index;
} audio_beat_event_t;
```

### 6.3 板端输入快照

```c
// board_input_snapshot_t（board_keys.h）
typedef struct {
    bool s[8];          // S1..S8 按下态（低电平有效）
    bool enc_down;      // 编码器按压稳定态
    bool enc_short_press; // 编码器短按释放事件
    bool enc_long_press;  // 编码器长按事件（≥800ms）
    bool s8_press;      // S8 独立去抖按下沿
    int8_t enc_delta;   // 编码器 detent 增量（+1/-1）
} board_input_snapshot_t;
```

`firmware/main/control/quick_settings.c` 管理 `NORMAL → VOLUME → BRIGHTNESS → NORMAL` 模式循环与 3 秒无操作超时；设置模式下编码器旋转由 `main.c` 以 5 为步进更新现有音量/亮度状态。

### 6.4 网页设备状态

`DeviceState`（[device-store.ts L33-L65](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/device-store.ts#L33-L65)）包含：sync、connected、bpm、bpmDraft、running、step、bar、tick、swing、variation、fill、click、drumMode、volume、volumeDraft、revision、pattern、patternDirty、keysDown、keyFlashUntil 等。

### 6.5 音符编号映射（GM Channel 10）

| Note | 用途 | 板端按键 | 轨索引 |
| --- | --- | --- | --- |
| 36 | Kick | S5 | 0 |
| 38 | Snare | S6 | 1 |
| 42 | Closed HH | S1 | 2 |
| 46 | Open HH | S2 | 3 |
| 39 | Clap | S3 | 4 |
| 37 | Rimshot | S4 | 5 |
| 76 | 重拍 click | — | — |
| 77 | 普通拍 click | — | — |

> 轨索引顺序（Kick/Snare/CHH/OHH/Clap/Rim）在固件 [clock.h](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/seq/clock.h#L76-L90) 和网页 [protocol.ts](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/protocol.ts#L26-L34) 中保持一致。

---

## 7. 协议规范

### 7.1 主机协议（USB Serial JSON Lines）

帧格式：UTF-8，一行一条 JSON，`\n` 结尾。非 `{` 开头的行忽略。协议版本 `hello.v = 2`。

详见 [docs/host-protocol.md](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/docs/host-protocol.md)。

**Device → Host 关键消息**：

| 消息 | 含义 |
| --- | --- |
| `hello` | 身份与能力（v=2, caps） |
| `state` | 完整状态快照（bpm/run/beat/step/bar/tick/swing/var/fill/rev/click/mode/vol） |
| `position` | 步进位置（播放中） |
| `beat` | 四分拍点（v1 兼容） |
| `note` | 实时打击回显 |
| `key` | 物理键反馈（i=0..7, v=按下/抬起） |
| `pattern` | 单 bank Pattern（bank/rev/p=hex） |
| `start`/`continue`/`stop` | 运输变化 |
| `ack`/`error` | 命令确认/失败 |

**Host → Device 关键消息**：

| 消息 | 含义 |
| --- | --- |
| `start`/`continue`/`stop` | 运输（Start 归零 / Continue 保留 / Stop 停止） |
| `bpm`/`swing` | 设置 BPM（60–240）/ Swing（50–75） |
| `variation`/`fill` | A/B 切换（量化到 16 分边界）/ Fill 覆盖 |
| `note` | Live Pad 触发 |
| `click`/`mode` | 节拍器层 / 鼓机层开关 |
| `volume` | 总音量（0–127） |
| `pattern_get`/`pattern_set` | Pattern 读写 |
| `save`/`record`/`ping` | 保存 / 叠录武装 / 请求全量同步 |

### 7.2 MIDI 语义

领域事件可映射为标准 MIDI，详见 [docs/midi-protocol.md](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/docs/midi-protocol.md)。当前用 Serial JSON 承载同等领域事件；标准 MIDI 字节由 [midi-adapter.ts](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/midi-adapter.ts) 适配层编解码。

| 领域事件 | 标准 MIDI |
| --- | --- |
| start / continue / stop | `0xFA` / `0xFB` / `0xFC` |
| 内部 tick ÷ 4 | `0xF8` Clock（24 PPQN） |
| step 位置 | SPP（1 MIDI Beat = 1/16 音符） |
| note n/v | Ch.10 Note On/Off |
| bpm / pattern / swing / rev | 设备管理命令（Serial JSON），**不伪装成通用 MIDI CC** |

### 7.3 为什么暂时不是 USB MIDI Class

ESP32-S3 的原生 USB PHY 同时承担烧录、Serial/JTAG 与 USB MIDI Class。macOS 上 ROM 先枚举成 JTAG/Serial，TinyUSB 再抢口时经常失败。因此采用两层设计：先稳定产品语义，当前用 USB Serial + JSON Lines 承载，未来满足门槛后可替换。详见 [docs/usb-midi-spike.md](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/docs/usb-midi-spike.md)。

---

## 8. 依赖关系

### 8.1 固件依赖

**ESP-IDF 组件依赖**（见 [main/CMakeLists.txt](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/firmware/main/CMakeLists.txt)）：

| 组件 | 用途 |
| --- | --- |
| `esp_driver_pcnt` | EC11 编码器硬件正交解码 |
| `esp_driver_gpio` | 按键 GPIO 读取 |
| `esp_driver_i2s` | I2S 音频输出（MAX98357A） |
| `esp_timer` | 微秒级时间戳 |
| `led_strip` | WS2812 RMT 驱动（本地 vendored 组件） |
| `freertos` | 音频任务、队列、自旋锁 |

**嵌入式资源**：6 个 `.raw` 鼓采样通过 `EMBED_FILES` 嵌入固件二进制。

**固件内部模块依赖**（调用方向）：

```
main.c ──▶ board_keys / board_power / led_status / audio_click / tempo / pattern / host_link
audio_click.c ──▶ sequencer（tick 回调）──▶ pattern（读取 bank）
              ──▶ clock.h（常量）/ board_pins / board_power
host_link.c ──▶ clock.h / pattern（hex 编解码、revision、swing、variation）
led_status.c ──▶ board_pins / board_power / led_strip
board_keys.c ──▶ board_pins
```

### 8.2 网页应用依赖

**npm 依赖**（见 [app/package.json](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/package.json)）：

| 依赖 | 用途 |
| --- | --- |
| `lucide` | 图标 |
| `typescript` ^5.8 | 语言 |
| `vite` ^6.2 | 构建 |
| `vitest` ^3.0 | 测试 |

**浏览器 API**：Web Serial API（`navigator.serial`），需 Chrome/Edge。

**网页内部模块依赖**：

```
main.ts ──▶ link.ts（BeatboxLink）──▶ device-store.ts（状态归约）
                                        ──▶ protocol.ts（解析）
link.ts ──▶ protocol.ts（clamp）──▶ pattern.ts（bankHex）
main.ts ──▶ pattern.ts（编辑操作）──▶ protocol.ts（hex 编解码）
        ──▶ pattern-io.ts（导入导出）──▶ pattern.ts
        ──▶ drum-icons.ts（图标）
        ──▶ midi-adapter.ts（MIDI 适配，可选）
```

### 8.3 桌面应用依赖

| 依赖 | 用途 |
| --- | --- |
| `electron` ^35.1 | 桌面封装（macOS WebView 无 Web Serial） |

桌面应用依赖网页应用的构建产物（`app/dist/`）或开发服务器（`:5173`）。

### 8.4 上游硬件依赖

项目建立在 [CY-CHENYUE/easyinput-board-cy](https://github.com/CY-CHENYUE/easyinput-board-cy) 开发板之上。该仓库提供 EasyInput V2.0 的硬件资料、板级安全边界和 AI 开发上下文。修改硬件脚位、BOOT、GPIO8 或外设代码前，应先核对上游开发板资料。

---

## 9. 项目运行方式

### 9.1 环境准备

- [EasyInput V2.0 开发板](https://github.com/CY-CHENYUE/easyinput-board-cy)
- 支持数据传输的 USB-C 线
- ESP-IDF 5.5.5，目标芯片 `esp32s3`
- Node.js 与 pnpm（>=10）
- Chrome 或 Edge（使用网页版本时）

### 9.2 构建与烧录固件

**macOS / Linux**：
```bash
cd firmware
. ~/esp/esp-idf/export.sh
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/cu.usbmodem* flash
```

**Windows（PowerShell）**：
```powershell
# 增量构建
powershell -ExecutionPolicy Bypass -File scripts\build_firmware.ps1

# 彻底重来
powershell -ExecutionPolicy Bypass -File scripts\build_firmware.ps1 fullclean

# 烧录（经 idf.sh 绕过 Git Bash MSYSTEM 问题）
bash scripts/idf.sh -p COM6 flash
```

> `led_strip` 已作为本地组件放在 `firmware/components/led_strip`，构建时不需要访问组件仓库。

烧录后关闭开发板电源再重新开机。端口名称随环境变化，不要写死。

### 9.3 启动网页应用

```bash
pnpm install
pnpm dev
```

用 Chrome/Edge 打开本地地址，点击"连接"，在串口授权窗口选择 Espressif 设备。收到 `hello` + `state` 后进入同步状态。

### 9.4 启动桌面应用

```bash
# 方式一：开发模式（两个终端）
pnpm dev          # 终端 1：网页开发服务器
pnpm desktop:dev  # 终端 2：Electron

# 方式二：构建后直接加载
pnpm desktop:start
```

### 9.5 运行测试

```bash
pnpm test         # 网页单元测试（Vitest）
```

测试覆盖串口链路（[link.test.ts](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/link.test.ts)）和协议编解码（[protocol.test.ts](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/app/src/protocol.test.ts)）。

### 9.6 静态检查

```bash
pnpm build
./scripts/check_board_baseline.sh
./scripts/check_timing_model.py
```

### 9.7 真机验收

```bash
python scripts/verify_device.py COM6
```

脚本通过 USB Serial 驱动板子，逐档核对 60/120/180/240 BPM 实际拍点间隔，并检查 A/B、Fill、Swing、Click、Volume 与 Stop。

**两个关键注意事项**（脚本已处理）：
1. 测速必须用 `beat` 事件帧，不能用 `state.bpm` 的 `beat` 字段（state 仅 2Hz 会欠采样）
2. 测 Pattern 相关功能前必须先发 `{"t":"mode","v":1}`（鼓机层默认关闭）

> 静态检查通过不等于真机验收完成。发声、灯光、BPM、Swing、长时间漂移、USB 插拔和 Pattern 同步仍应在真实硬件上验证。

### 9.8 硬件交互速查

| 操作 | 行为 |
| --- | --- |
| 旋转编码器 | 调整 BPM（60–240） |
| 短按编码器或 S8 | Play / Stop |
| S1–S6 | Closed HH / Open HH / Clap / Rim / Kick / Snare |
| S7 短按 | 切换 Pattern A / B |
| S7 长按 | 进入 Fill，松开返回 |

---

## 许可

本项目代码采用 [MIT License](file:///d:/Project/codex/EasyInput_Class3/easyinput-beatbox/LICENSE) 开源。仓库中来自第三方的图标、音频采样及其他素材，继续遵循其所在目录中标注的原始许可条款。
