# EasyInput Beatbox 主机协议

## 结论

对这套板子，**v1.1 MVP 提供 USB-Serial/JTAG + Web Serial 和 Wi-Fi SoftAP + WebSocket 两条链路**。
两条链路共享 Host Protocol、Command Dispatcher、设备状态和广播逻辑。消息是**领域命令/事件**；它们可以映射到 MIDI 语义（见 `midi-protocol.md`），但 JSON 本身不是 MIDI 字节流。

为什么不先上 USB MIDI class device：

- ESP32-S3 的 USB-OTG 与 USB-Serial/JTAG **共用一根 PHY**
- macOS 上 ROM 会先枚举成 JTAG/Serial；TinyUSB 再抢口时经常失败或需拔插/烧 eFuse
- EasyInput 日常烧录也依赖该串口；先保证配套 UI 稳定自动连接更重要

## 时钟合同

| 域 | 分辨率 | 说明 |
| --- | --- | --- |
| 板端内部 | **96 PPQN** | 音频采样时钟派生；唯一实时主时钟 |
| 对外 MIDI Clock | **24 PPQN** | 1 MIDI Clock = 4 内部 tick |
| 16 分音符 | 24 内部 tick | 1 MIDI Beat (SPP) = 6 MIDI Clock = 24 tick |
| 四分音符 | 96 内部 tick | 节拍器 accent 周期 |

板端永远是音频主时钟。主机不得驱动发声时基。

## 帧格式

USB 使用 UTF-8 JSON Lines，一行一条 JSON，`\n` 结尾；非 `{` 开头的行忽略（兼容偶发日志）。WebSocket 使用 UTF-8 TEXT frame，一个 frame 对应一个完整 JSON message，不附加换行。

| 传输 | endpoint / 设备侧入口 | session 上限 | 接收限制 |
| --- | --- | ---: | --- |
| USB Serial/JTAG | USB Serial 驱动 | 1 | JSON Lines，单条 2 KB |
| Wi-Fi SoftAP | `ws://192.168.4.1/ws` | 4 | TEXT frame，单帧 2 KB |

WebSocket 接收路径只做有界 frame 接收并进入统一 `host_protocol_receive(session, data, len)` 队列；命令回调在设备主循环中执行，避免 HTTP 任务直接阻塞音频或 NVS。状态变化使用统一 `host_broadcast` 广播到当前在线 session，多个客户端同时写入时采用 Last Writer Wins。

协议版本：`hello.v = 2`。v1 客户端仍可读 `state` / `beat` / `start` / `stop`。

### Device → Host

| 消息 | 含义 |
| --- | --- |
| `{"t":"hello","v":2,"name":"EasyInput Beatbox","caps":["drum","pattern","swing","volume","record","brightness","battery","uptime","storage"]}` | 身份与能力 |
| `{"t":"state","bpm":120,"run":0,"beat":0,"step":0,"bar":0,"tick":0,"swing":50,"var":0,"fill":0,"rev":1,"click":1,"mode":0,"vol":100,"bright":40,"bat_mv":4012,"bat_pct":81,"ext_power":1,"charging":0,"uptime_s":3725}` | 完整状态快照（约 2 Hz + 事件） |
| `{"t":"position","bar":0,"step":0,"beat":0,"tick":0,"accent":1}` | 步进位置（播放中） |
| `{"t":"beat","accent":1,"beat":0,"step":0}` | 四分拍点（v1 兼容；含 step0–15） |
| `{"t":"note","n":36,"v":127}` | 实时打击（Live Pad / 序列触发回显） |
| `{"t":"key","i":0,"v":1}` | 物理键反馈：`i`=0..7 对应 S1..S8，`v`=按下/抬起 |
| `{"t":"pattern","bank":0,"rev":1,"p":"<192 hex>"}` | 单 bank Pattern（96 字节 velocity 的 hex）；全量同步时连发 bank 0/1/2 三行，避免长行截断 |
| `{"t":"start"}` / `{"t":"continue"}` / `{"t":"stop"}` | 运输变化 |
| `{"t":"ack","cmd":"pattern_set","ok":1,"rev":2}` | 命令确认 |
| `{"t":"error","cmd":"...","msg":"..."}` | 命令失败 |

字段约定：

- `beat`：小节内四分拍 `0..3`
- `step`：16 步网格位置 `0..15`
- `tick`：小节内 96 PPQN 位置 `0..383`（4 拍 × 96）
- `swing`：`50..75`（百分数；50 = 直拍）
- `var`：`0=A` / `1=B`
- `fill`：`0/1` Fill 按住态
- `rev`：Pattern 修订号，仅用于显示与同步排序；设备采用最后写入者生效，不向用户暴露冲突
- `mode`：鼓机层开关，`0` 关 / `1` 开；上电默认 `0`（可与节拍器同时开）
- `vol`：总音量 `0..127`（默认 `100`）
- `bright`：WS2812 全局亮度 `0..100`（默认 `100`）；只缩放动画输出，不关闭共享外设电源
- `click`：节拍器 click 层开关，与鼓机层独立；上电默认 `1`
- `bat_mv`：估算电池电压，单位 mV；ADC 校准不可用或读数无效时省略
- `bat_pct`：依据锂电电压曲线估算的 `0..100` 百分比，不是精密电量计读数；无有效电压时省略
- `ext_power`：`0/1`，是否检测到外部供电
- `charging`：`0/1`，是否处于充电状态；只有 `ext_power=1` 时才可能为 `1`
- `uptime_s`：本次启动后的秒数
- `p` / `a` / `b` / `f`：`6 × 16 = 96` 字节，按轨串联（Kick / Snare / CHH / OHH / Clap / Rim），每字节 velocity `0`=关、`1..127`=开

### Host → Device

| 消息 | 含义 |
| --- | --- |
| `{"t":"start"}` | 从 step 0 / tick 0 开始 |
| `{"t":"continue"}` | 从停止位置继续 |
| `{"t":"stop"}` | 停止并保留位置 |
| `{"t":"bpm","v":128}` | 设置 BPM（60–240） |
| `{"t":"swing","v":66}` | 设置 Swing（50–75） |
| `{"t":"variation","v":0}` | 选择 A/B（量化到下一 16 分边界生效） |
| `{"t":"fill","v":1}` | 进入/退出 Fill 覆盖 |
| `{"t":"note","n":36,"v":127}` | Live Pad 触发 |
| `{"t":"click","v":1}` | 启用/关闭节拍器 click 层 |
| `{"t":"mode","v":0}` | 启用/关闭鼓机 Pattern 层 |
| `{"t":"volume","v":100}` | 设置总音量（0–127） |
| `{"t":"brightness","v":40}` | 设置全局灯光亮度（0–100） |
| `{"t":"pattern_get"}` | 请求 `pattern_dump` |
| `{"t":"pattern_set","bank":0,"rev":1,"p":"<192 hex>"}` | 写入单 bank；设备采用最后写入者生效 |
| `{"t":"save"}` | 停止状态下将 A/B/Fill、BPM、Swing、音量、亮度和播放层设置持久化到 NVS，并同步独立设备偏好；播放中拒绝 |
| `{"t":"record","v":1}` | 主机叠录武装：`1` 时锁定 S7 / S8 / 编码器启停；`0` 解除 |
| `{"t":"ping"}` | 请求 `hello` + 紧随 `state` + `pattern_dump` |

## 运输语义

| 命令 | 行为 |
| --- | --- |
| Start | 位置归零，下一音频块起跑 |
| Stop | 停止发声调度，保留 `bar/step/tick` |
| Continue | 从保留位置继续（不归零） |

## 配套 UI

`app/` 使用 `DeviceTransport` 抽象，提供 `SerialTransport` 和 `WebSocketTransport`：

1. USB 首次点击「USB 连接」，授权 Espressif（VID `0x303A`）串口；之后插拔可自动重连
2. Wi-Fi 连接到 `EasyInput-XXXX` 热点后，使用 `ws://192.168.4.1/ws` 连接
3. WebSocket 断线采用 0.5 / 1 / 2 / 4 / 8 / 10 秒指数退避并带轻微 jitter；重连后发送 `ping` 请求重新同步
4. 仅在收到合法 `hello` + `state` 后进入 `synced`
5. Pattern 编辑使用本地 draft + `rev` 提交；冲突时以设备权威并提示用户

当前限制：SoftAP-only、开发测试密码、无认证/租约、无 BLE/STA/mDNS/OTA/TLS/WSS。后续阶段再加入 BLE provisioning 和 STA。

能力兼容规则：

- 客户端根据 `hello.caps` 显示新功能；旧固件没有对应 capability 时隐藏亮度和遥测界面。
- 只有声明 `storage` capability 时才启用“保存到设备”；保存结果使用既有 `ack.cmd=save`。播放中设备返回 `ok=0` 和 `error.msg=transport_running`，主机应先停止再保存。
- `state` 是设备权威状态。亮度和音量滑块可先显示本地预览，随后以设备回传值确认。
- 设备播放期间不执行作品或偏好 NVS 写入；音量/亮度先在 RAM 即时生效，停止且连续 2 秒无修改后自动保存独立偏好。
- `bat_mv` / `bat_pct` 是可选字段；缺失代表当前电池采样不可用，客户端必须显示 `—`，不能沿用旧值。
- 断开设备后，电池、供电、充电和开机时长全部清空。

## 与 MIDI 的对应

见 `midi-protocol.md`。摘要：

| 领域事件 | 标准 MIDI |
| --- | --- |
| start / continue / stop | `0xFA` / `0xFB` / `0xFC` |
| 内部 tick ÷ 4 | `0xF8` Clock（24 PPQN） |
| step 位置 | Song Position Pointer（1 MIDI Beat = 1/16 音符） |
| note n/v | Ch.10 Note On/Off |
| bpm / pattern / swing / rev | **设备管理命令**（Serial JSON）；不是通用 MIDI CC |

不要再声称 CC16/17 是标准 BPM。
