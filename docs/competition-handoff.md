# EasyInput Beatbox 参赛版开发交接

更新时间：2026-08-30  
项目分支：`main`  
基线提交：`595c9f0 完善五彩灯效与设备联调资料`  
远程仓库：<https://github.com/hyzshua1230/easyinput-beatbox>  
当前状态：参赛版改动已实现、编译、刷入和真机验证，尚未提交 Git。

## 1. 作品定位

EasyInput Beatbox 是运行在 EasyInput V2.0 开发板上的离线节拍器与鼓机。

- ESP32-S3 负责实时音频、96 PPQN 时钟、Pattern、实体按键、灯光和持久化。
- 网页端通过 Web Serial 负责可视化编曲、智能生成、Remix、演出和标准文件导出。
- 断开电脑后，开发板仍能独立播放和演奏。
- 当前 AI/智能生成采用本地确定性规则引擎，比赛现场无需网络和 API Key。

作品主叙事：

```text
自然语言描述节奏
→ 生成 Pattern A/B/Fill
→ 网页调整力度与 Remix
→ 同步到开发板
→ 实体演奏与 S7 变奏
→ 保存到设备
→ 导出 JSON / MIDI
```

## 2. 硬件身份与安全边界

下列名称指向同一套硬件：

- 产品名：EasyInput V2.0
- 固件板型：`v2`
- PCB 丝印：AI Keyboard V2.1

已验证目标为 ESP32-S3，USB Serial/JTAG 端口为 COM6；设备 MAC 尾号为 `9F:D8`。

必须遵守：

- S1～S8：GPIO `2, 47, 38, 41, 1, 6, 7, 48`。
- 编码器 A/B/按压：GPIO `17/16/18`。
- 五颗 WS2812 共用 GPIO12。
- GPIO8 是 LED、麦克风和扬声器共享电源，高有效，不能作为单独灯光开关。
- 电池检测：GPIO5 使能、GPIO4 ADC、GPIO40 外部供电、GPIO39 充电状态。
- 原生 USB 使用 GPIO19/20。
- 当前板进入下载模式：开机状态短按并松开一次 BOOT。
- 手动下载后恢复正常启动：板上电源开关关机再开机，不再次按 BOOT。
- 未重新验明芯片和 MAC、未取得明确确认，不刷机。
- 不执行 `erase-flash`，除非用户明确要求清除持久数据。

## 3. 当前已完成功能

### 3.1 板端节拍与声音

- 60～240 BPM。
- I2S 32 kHz 音频时钟派生 96 PPQN 内部时间轴。
- Click 与 Drum Pattern 两个独立播放层。
- Kick、Snare、Closed Hi-hat、Open Hi-hat、Clap、Rimshot 六种鼓音。
- 多 voice 混音和 Live Pad。
- 六轨 × 16 Step、A/B Variation、Fill、50%～75% Swing。
- S1～S6 打击，S7 A/B/Fill，S8/编码器按压启停。

### 3.2 灯光

- 五色低亮度流光。
- 普通拍、重拍和停止状态分层。
- BPM 调整预览。
- 网页 0～100% 全局亮度控制。
- S7 切换 A/B 的方向提示。
- Fill 按住期间的暖橙/洋红舞台灯效。
- 全部灯光统一经过全局亮度缩放，不关闭 GPIO8。

### 3.3 USB 与协议

- USB Serial/JTAG 驱动模式双向通信。
- UTF-8 JSON Lines，`hello.v = 2`。
- 设备周期输出 `hello`、`state`、位置、按键、音符和 Pattern。
- 普通控制由完整 `state` 回读确认。
- Pattern 和保存使用 ACK。
- capability：

```json
[
  "drum",
  "pattern",
  "swing",
  "volume",
  "record",
  "brightness",
  "battery",
  "uptime",
  "storage"
]
```

### 3.4 电源与遥测

- 电池电压 ADC 多次采样及校准。
- 锂电百分比曲线估算。
- 外部供电与充电状态。
- 本次开机时长。
- 网页断开后清除过期遥测数据。

电池百分比不是 fuel gauge 精密读数，仍需使用万用表完成多电压点校准。

### 3.5 NVS 持久化

`{"t":"save"}` 会保存：

- Pattern A/B/Fill。
- Pattern revision。
- BPM 与 Swing。
- Click 与 Drum 层状态。
- Master Volume。
- LED Brightness。

网页仅在设备声明 `storage` capability 时启用“保存到设备”，并根据
`ack.cmd=save` 显示成功或失败。

### 3.6 网页参赛功能

- 五套预设：Pop、Hip-Hop、EDM、City Pop、Rock。
- 离线智能节奏助手。
- 支持从描述识别风格、BPM、Swing、密度、能量和自然力度。
- 一键 Humanize、提升能量和精简。
- Velocity 深浅显示。
- 力度滑块、右键分档、滚轮微调。
- 编辑模式与演出模式。
- Pattern JSON 导入/导出。
- 标准 MIDI Type 0 文件导出。
- 网页 REC 量化叠录。
- 自动重连和串口并发保护。

## 4. 当前代码结构

```text
firmware/main/
├── main.c                    应用协调、实体交互、协议 handler
├── device_storage.c/.h       NVS 当前作品持久化
├── board/
│   ├── board_pins.h          板级引脚
│   ├── board_power.c/.h      GPIO8 共享电源
│   ├── board_keys.c/.h       S1～S8 与编码器
│   └── board_battery.c/.h    电池与供电遥测
├── audio/audio_click.c/.h    I2S、采样、混音和音频时钟
├── seq/
│   ├── tempo.c/.h
│   ├── pattern.c/.h
│   └── sequencer.c/.h
├── ui/led_status.c/.h        五彩流光及 A/B/Fill 提示
└── host/host_link.c/.h       USB Serial v2 协议

app/src/
├── main.ts                   页面与交互
├── link.ts                   Web Serial 与命令协调
├── device-store.ts           设备权威状态 reducer
├── protocol.ts               协议类型与范围
├── pattern.ts                Pattern 数据操作
├── groove-tools.ts           五套预设、智能生成和 Remix
├── midi-file.ts              标准 MIDI 文件生成
├── pattern-io.ts             Pattern JSON 导入/导出
└── styles.css                编辑/演出模式视觉
```

## 5. 当前验证证据

### 5.1 构建

- ESP-IDF：5.5.5。
- Target：`esp32s3`。
- 应用镜像：`0x600b0`，393,392 字节。
- 最小应用分区剩余：63%。
- Bootloader、分区表和应用镜像已刷入真机并通过哈希校验。

### 5.2 网页

- Vitest：22/22 通过。
- TypeScript/Vite 生产构建通过。
- 浏览器实测通过：
  - 智能生成解析 `112 BPM / City Pop / B 段推进 / 自然力度`。
  - 演出模式进入和退出。
  - Velocity 从 110 调整为 96 并同步。
  - 新版 `storage` capability 正确启用保存按钮。
  - 保存 ACK 正确显示“当前作品已保存到设备”。
  - 页面无 JavaScript error。

### 5.3 真机

自动验证覆盖：

- 60、120、180、240 BPM。
- Pattern A/B。
- Fill。
- Swing 50/66。
- Click 开关。
- Volume 70/100。
- Brightness 20%/100%。
- Uptime 递增。
- 电池与外接电源状态。
- NVS 保存 ACK。
- 六种 Live Pad 命令。
- Stop。

完整验证首轮为 18/19；60 BPM 测试期间出现实体 `key`/`stop` 干扰并被改为 68 BPM。
单独重测结果为 60.49 BPM，误差 0.82%，通过。所有验证项目最终通过。

串口重新连接后恢复已保存的 120 BPM，NVS 加载路径已生效。

### 5.4 板级静态扫描

- 23 PASS。
- 2 WARN。
- 0 FAIL。

两个 WARN：

1. 静态扫描无法自动证明 GPIO8 高有效语义。
2. 静态扫描无法证明共享电源的实际稳定时序。

它们需要代码复核和真实硬件现象，不能被描述成扫描失败。

## 6. 构建、启动和验证

### 网页

```powershell
pnpm test
pnpm build
pnpm dev
```

客户端地址：

```text
http://127.0.0.1:5173/
```

### 固件

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build_firmware.ps1
```

脚本复用本地 ESP-IDF 5.5.5，不需要联网下载组件。

### 真机验证

系统 Python 可能没有 `pyserial`。当前机器可直接复用 ESP-IDF Python：

```powershell
C:\Espressif\tools\python\v5.5.5\venv\Scripts\python.exe `
  scripts\verify_device.py COM6
```

运行验证前必须让网页、桌面客户端和其他串口程序断开 COM6。

## 7. 已知风险与待人工确认

### 必须补充

- 真实观察 S7 A/B 方向灯效是否容易理解。
- 真实观察长按 S7 的 Fill 灯效是否足够明显但不刺眼。
- 完整断电上电后再次验证 NVS 项目恢复。
- 使用不同电量完成电池曲线校准。
- 在安静和嘈杂环境下录制最终演示视频。
- 验证网页快速刷新、USB 拔插和长时间运行。

### 当前设计边界

- 智能节奏助手是离线规则引擎，不应宣传成云端大模型。
- 当前只持久化一个作品，不是多项目槽。
- 当前 MIDI 是文件导出，不是 USB MIDI Class。
- 当前 Song 结构固定为导出时的 A/A/B/B/Fill，不是完整 Song 编辑器。
- 麦克风尚未进入实时音频链路。

## 8. 下一轮推荐优化

下一轮主题建议为：

> 从“功能完整的智能鼓机”升级为“能够完成整首作品的 AI 演奏乐器”。

### P0：声音专业化

1. Closed Hi-hat 对 Open Hi-hat 的 choke。
2. Master soft clip，降低多音色叠加爆音风险。
3. 每轨 Volume、Mute 和 Solo。
4. Ghost Note 音色差异。

验收：

- Open Hi-hat 播放时触发 Closed Hi-hat，可立即自然收音。
- 六轨同时触发不出现明显数字削波。
- 网页 Mixer 状态由设备回读确认。

### P1：AI 模型适配层

保留当前离线生成作为 fallback，增加可插拔模型接口：

```text
用户描述
→ 模型输出 GroovePlan JSON
→ 本地 schema 校验
→ Pattern 转换
→ 差异预览
→ 用户确认后同步设备
```

重点能力：

- 基于 A 生成 B。
- 只修改指定轨道。
- 生成结尾 Fill。
- 保持节奏，仅调整力度。
- 修改前后差异高亮与一键撤销。

模型不能直接发送串口命令。

### P1：Song 模式

- A/B/Fill 段落编排。
- 每段重复次数。
- 小节边界量化切换。
- 当前段落与下一段落显示。
- 按 Song 结构导出 MIDI。

第一版由网页调度段落，不把完整 Song 放进设备。

### P2：五个项目槽

建议扩展协议：

```json
{"t":"project_list"}
{"t":"project_save","slot":1,"name":"Neon City"}
{"t":"project_load","slot":1}
{"t":"project_delete","slot":1}
```

状态增加：

```json
{"slot":1,"project_name":"Neon City","dirty":0}
```

删除项目必须二次确认；保存和加载继续使用 ACK。

### P2：演出与诊断

- 当前段落和下一段倒计时。
- 编辑锁定。
- 自动演示。
- 固件、协议、capability 和 USB 状态。
- S1～S8、编码器、灯光和六音色自检。
- 不含隐私信息的诊断 JSON 导出。

### 暂缓

- USB MIDI Class。
- 板载麦克风实时识别。
- 多轨音频录制。
- 复杂混响与效果器。
- 设备直接联网调用 AI。

## 9. 推荐的 90 秒参赛演示

1. 设备脱离电脑播放已保存作品。
2. 连接网页并展示电量、状态和作品。
3. 输入“112 BPM 轻快 City Pop，B 段更有推进感”。
4. 智能生成 A/B/Fill 并展示设计说明。
5. 调整一个音符的力度。
6. 播放 A，使用 S7 切换 B，长按进入 Fill。
7. 用实体 Pad 加入现场演奏。
8. 切换演出模式。
9. 保存到设备并导出 MIDI。
10. 重新连接后展示作品恢复。

## 10. Git 与交付状态

当前基线：

- 分支：`main`。
- HEAD：`595c9f0`。
- `origin`：`hyzshua1230/easyinput-beatbox`。
- 本轮代码、文档和测试尚未提交。

新增的重要文件：

- `app/src/groove-tools.ts`
- `app/src/groove-tools.test.ts`
- `app/src/midi-file.ts`
- `firmware/main/device_storage.c`
- `firmware/main/device_storage.h`
- `firmware/main/board/board_battery.c`
- `firmware/main/board/board_battery.h`
- `docs/development-handoff.md`
- `docs/competition-handoff.md`

`.understand-anything/` 是本地分析缓存，不应提交。

建议提交前执行：

```powershell
git diff --check
pnpm test
pnpm build
powershell -ExecutionPolicy Bypass -File scripts\build_firmware.ps1
```

不要自动提交、推送、清理缓存或改写用户 Git 历史；由仓库所有者决定提交边界。
