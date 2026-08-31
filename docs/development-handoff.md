# EasyInput Beatbox 开发交接

更新时间：2026-08-30  
当前分支：`main`  
当前提交：`595c9f0 完善五彩灯效与设备联调资料`  
远程仓库：<https://github.com/hyzshua1230/easyinput-beatbox>

## 1. 项目定位

EasyInput Beatbox 是运行在 EasyInput V2.0 开发板上的离线节拍器和鼓机。

- 固件在 ESP32-S3 上负责按键、编码器、音频时钟、鼓机音序、灯光和设备状态。
- 网页端通过 Web Serial 与开发板通信，负责控制、Pattern 编辑和状态展示。
- 桌面端复用同一套网页界面，通过 Electron 提供支持 Web Serial 的运行环境。
- 设备断开网页后仍可独立播放，网页不是音频时钟来源。

当前硬件名称 `EasyInput V2.0`、固件板型 `v2` 和 PCB 丝印 `AI Keyboard V2.1`
指向同一套硬件基线。

## 2. 当前版本状态

### 已完成

- S1～S6 六个鼓垫、S7 A/B 与 Fill、S8/编码器短按独立启停的固件逻辑。
- 编码器长按 On-device Quick Settings：音量/亮度调节、3 秒超时和 5 颗 RGB 电平反馈。
- 60～240 BPM、96 PPQN 内部音频时钟、Swing、A/B/Fill Pattern。
- MAX98357A 扬声器 I2S 输出及多音色混音。
- 5 颗 WS2812 五彩流光灯效：
  - 五色同时存在并随节拍流动；
  - 重拍有柔和增强；
  - 停止状态保持极暗蓝色；
  - 调整 BPM 时显示五档速度预览。
- USB Serial v2 JSON 协议及网页端状态同步框架。
- USB Serial/JTAG 驱动模式的双向收发，解决主机命令未被固件稳定消费的问题。
- 网页音量与灯光亮度控制，均由设备 `state` 回读确认。
- 电池估算电压/电量、外部供电、充电状态和开机时长遥测。
- 当前作品 NVS 持久化与 `storage` capability。
- S7 A/B 方向提示和 Fill 专属舞台灯效。
- 五套网页预设、演出模式、Velocity 编辑、一键 Remix、离线智能生成和 MIDI 导出。
- 网页串口连接/断开并发保护和对应自动测试。
- 本地 vendored `led_strip` 组件，固件构建不需要访问组件仓库。
- ESP-IDF 5.5.5 Windows 构建脚本和真机验证脚本。
- 作业说明、视频脚本、证据清单和代码 Wiki。

### 已验证

- 固件使用 ESP-IDF 5.5.5 构建成功。
- 目标芯片为 `esp32s3`。
- 当前应用镜像大小为 `0x60000`，即 393,216 字节。
- 最小应用分区剩余 62%。
- Bootloader、分区表和应用镜像已在真机刷写并通过哈希校验。
- 设备启动后可以持续输出合法的 `hello` 和 `state` JSON。
- 网页端 22 个自动测试和生产构建通过。
- 独立 TypeScript 类型检查仍有既有 `app/src/midi-file.ts:73` 的 `BlobPart` 类型兼容错误；本次 Quick Settings 未修改该文件。
- 60～240 BPM 与 Swing 时序模型验证通过。

## 3. 当前最重要的问题

### 3.1 网页控制无法稳定写入设备（已实现修复，待刷机验收）

现象：

- 设备到电脑方向正常，网页能够读取 `hello`、`state` 等消息。
- 电脑到设备方向异常，串口写入可能超时。
- 网页音量滑块会先显示本地值，但设备仍回报原音量，随后界面恢复旧值。
- BPM、Swing、鼓机开关、Pattern 和其他网页控制也可能受到相同问题影响。

修复内容：

- `host_link_init()` 已安装 `usb_serial_jtag_driver` 并配置 RX/TX 缓冲。
- VFS 输出切换到驱动模式，主机输入改为显式调用 `usb_serial_jtag_read_bytes()`。
- 保留原有逐行 JSON 解析和协议 v2。
- 真机验证脚本增加 `write_timeout`，避免主机写入异常时无限等待。

验收标准：

- 主机发送 `{"t":"ping"}` 后，设备立即回传 `hello`、Pattern 和 `state`。
- 音量依次设置为 127、60、10、0，设备回传的 `state.vol` 与命令一致。
- 音量 0 时真机静音，恢复到 100 后正常发声。
- 连续快速拖动滑块不会阻塞、断开或产生旧命令覆盖新命令。

### 3.2 S7 的反馈不明显

当前设计：

- S7 短按：请求切换 Pattern A/B。
- S7 按住超过 280 ms：进入 Fill，松开退出。
- 网页 REC 武装时会锁定 S7。

已知体验问题：

- 设备默认处于节拍器模式并停止播放，此时 A/B 和 Fill 没有可听差异。
- A/B 请求只有音序器 tick 到达十六分音符边界时才真正应用。
- `sequencer_on_tick()` 目前受鼓机模式控制；未开启鼓机时，A/B 请求可能一直处于等待状态。
- 当前灯光没有明确显示 A、B 或 Fill 状态。
- 一次 20 秒串口采样没有捕获到 S7 的 `key i=6` 消息；如果采样期间确实按下了 S7，
  还需要继续检查 GPIO7 的实物输入。

建议后续单独处理：

- 停止状态下立即应用 A/B；播放状态继续在节拍网格边界切换。
- 用灯光短暂提示 A、B 和 Fill。
- 先做 S6/S7/S8 对照采样，再判断是否存在 GPIO7 硬件问题。

## 4. 本轮扩展状态

以下功能已实现、刷入目标设备并完成自动真机协议验证：

1. 修复网页音量及其他控制命令的下行接收。
2. 增加 0～100% 灯光亮度控制。
3. 显示估算电池电量、外部供电和充电状态。
4. 显示本次开机时长。

这四项都应沿用同一套 USB Serial v2 协议和状态协调模型。

## 5. 协议扩展约束

### 兼容策略

- 继续使用换行分隔 JSON，一条消息一行。
- 保持 `hello.v = 2`。
- 新状态字段均为可选字段，旧网页忽略后仍可工作。
- 新网页必须根据 `hello.caps` 判断能力，连接旧固件时隐藏或禁用新功能。
- 设备回传的完整 `state` 是最终真值；网页本地修改只作为短暂交互预览。
- 普通控制命令继续用 `state` 回读确认，不额外引入一套 ACK。
- Pattern 写入和保存等事务型操作继续使用现有 ACK。

### 能力声明

当前能力声明为：

```json
{
  "t": "hello",
  "v": 2,
  "name": "EasyInput Beatbox",
  "caps": [
    "drum",
    "pattern",
    "swing",
    "volume",
    "record",
    "brightness",
    "battery",
    "uptime"
  ]
}
```

### 亮度命令

```json
{"t":"brightness","v":45}
```

- `v` 范围为 `0..100`。
- 固件负责最终 clamp。
- 处理完成后立即发送完整 `state`。

### 状态扩展

```json
{
  "t": "state",
  "bpm": 120,
  "run": 1,
  "beat": 0,
  "step": 0,
  "bar": 2,
  "tick": 0,
  "swing": 50,
  "var": 0,
  "fill": 0,
  "rev": 1,
  "click": 1,
  "mode": 1,
  "vol": 80,
  "bright": 45,
  "bat_mv": 3970,
  "bat_pct": 76,
  "ext_power": 1,
  "charging": 1,
  "uptime_s": 3725
}
```

字段语义：

| 字段 | 范围 | 说明 |
| --- | --- | --- |
| `bright` | 0～100 | 全局灯光亮度 |
| `bat_mv` | 正整数 | 估算电池电压，单位 mV |
| `bat_pct` | 0～100 | 估算电量；读数无效时省略 |
| `ext_power` | 0/1 | USB/外部供电是否存在 |
| `charging` | 0/1 | 仅在外部供电存在时有意义 |
| `uptime_s` | 非负整数 | 本次启动后的秒数 |

新增字段后应扩大固件 `state` 输出缓冲区，并增加长度测试，避免 JSON 被截断。

## 6. 灯光亮度实现建议

在现有动画亮度外增加全局亮度：

```text
最终通道值 = 动画通道值 × 用户亮度 / 100
```

要求：

- 默认亮度 100，升级后保持当前视觉效果。
- 所有灯光路径统一应用：启动提示、停止状态、BPM 预览、普通拍和重拍。
- 亮度 0 时发送 WS2812 黑帧。
- 不得因为亮度为 0 而关闭 GPIO8；GPIO8 同时给 LED、麦克风和扬声器供电。
- 第一版不写入 NVS，重启恢复默认值；持久化可作为后续功能。

## 7. 电池与供电状态实现建议

硬件资源：

| 功能 | GPIO | 语义 |
| --- | ---: | --- |
| 电池分压使能 | 5 | 高有效 |
| 电池电压采样 | 4 / ADC1_CH3 | 板上约为 VBAT/2 |
| 外部供电检测 | 40 | 低表示存在 |
| 充电状态 | 39 | 外部供电存在时，高=充电中，低=充满 |

建议新增：

```text
firmware/main/board/board_battery.c
firmware/main/board/board_battery.h
```

采样流程：

1. 拉高 GPIO5。
2. 等待分压稳定；具体时间属于项目参数，需要真机验证，不能声称是板级最小值。
3. 使用 ADC oneshot 多次采样并滤波。
4. 使用 ESP-IDF ADC calibration 转换为毫伏。
5. 按实际分压比例还原电池电压。
6. 拉低 GPIO5，减少分压长期耗电。
7. 缓存结果，约每 10 秒更新一次；`state` 可以继续约 2 Hz 发送缓存值。

注意：

- 板上没有专用 fuel gauge。
- `bat_pct` 只能是电压曲线估算值，不能承诺精密剩余容量。
- USB 供电、充电和扬声器大负载都会影响瞬时电压。
- 最终应使用万用表做至少三个电压点的实板校准。

## 8. 开机时长实现建议

- 使用 `esp_timer_get_time()` 的单调时间。
- 转换为秒后放入 `state.uptime_s`。
- 网页显示为“运行 1 小时 02 分”。
- 该值只代表本次启动，关机、复位或刷机后归零。
- 不写入 Flash，不做累计运行时间。

## 9. 前端状态协调

完整链路必须保持一致：

```text
网页控件
  → link.ts 发送命令
  → USB Serial JSON
  → host_link 解析
  → main handler
  → Audio / LED / Battery 模块
  → 完整 state 回传
  → protocol.ts 类型解析
  → device-store reducer
  → main.ts 渲染
```

需要同步修改：

- `app/src/protocol.ts`
- `app/src/device-store.ts`
- `app/src/link.ts`
- `app/src/main.ts`
- `app/src/styles.css`
- 对应前端测试
- `firmware/main/host/host_link.c/.h`
- `firmware/main/main.c`
- `firmware/main/ui/led_status.c/.h`
- `firmware/main/board/board_pins.h`
- 新增 `board_battery.c/.h`
- `firmware/main/CMakeLists.txt`
- `docs/host-protocol.md`
- `README.md`

设备断开或状态过期时，电量、供电和开机时长必须显示为 `—`，不能继续把旧数据显示成实时状态。

## 10. 推荐实施顺序

### 阶段 A：恢复双向协议（代码完成）

1. 安装 USB Serial/JTAG 驱动并切换 VFS。
2. 验证 `ping`、音量、BPM、Swing、模式和启停。
3. 给主机写入超时、断开和重连补回归测试。

完成门槛：已有控制全部可以被设备接收并回读。

### 阶段 B：亮度控制（代码完成）

1. 固件增加全局亮度。
2. 扩展 capability、命令和 `state`。
3. 网页增加亮度滑块。
4. 验证 0%、20%、50%、100% 和运行中快速调节。

完成门槛：网页值、设备状态和实物亮度一致，音频不受影响。

### 阶段 C：设备遥测（代码完成，电池曲线待真机校准）

1. 增加电池采样模块。
2. 增加外部供电和充电检测。
3. 增加开机时长。
4. 扩展协议类型、store 和界面。
5. 校准电池电压与百分比曲线。

完成门槛：电压读数稳定、供电状态正确、uptime 单调递增。

### 阶段 D：完整验收（协议与客户端已完成，物理观感仍需人工确认）

1. 前端自动测试、类型检查和生产构建。
2. ESP-IDF 5.5.5 固件构建。
3. 重新执行板级静态检查。
4. 已验明 `COM6` / `ESP32-S3` / `C4:9E:7E:07:9F:D8` 并在用户授权后刷机。
5. 新版自动真机项目均通过：完整运行中 18/19，60 BPM 因现场按键干扰后单独重测通过；NVS 保存 ACK、恢复和网页保存回执均验证成功。
6. 更新协议文档与作业证据。

## 11. 构建与刷机

Windows 本地构建：

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build_firmware.ps1
```

本项目使用 ESP-IDF 5.5.5，与 EasyInput V2.0 的其他固件项目共用本地环境。
不要因为课程原案例使用 5.4.1 就自动安装第二套工具链。

刷机前必须：

1. 重新扫描端口。
2. 读取芯片类型和 MAC，确认是 ESP32-S3 且为目标设备。
3. 向用户报告目标并取得本次明确确认。
4. 使用明确端口刷入。

EasyInput V2.0 进入下载模式的操作是：开机状态下短按并松开一次 BOOT。
手动下载完成后，使用板上电源开关关机再开机恢复正常启动，不要再次按 BOOT。

## 12. 操作边界

- 未经确认，不联网下载依赖、不安装工具链。
- 未经确认，不修改系统 PATH、全局 Git 配置、驱动或注册表。
- 未经验明芯片和设备身份，不刷机。
- 不执行 `erase-flash`，除非用户明确要求并了解会清除持久数据。
- 不把 GPIO8 当作单独的灯光开关。
- 不把电池百分比描述成精密测量。
- 保留用户已有修改，不清理或覆盖无关文件。

## 13. Git 状态说明

交接文档生成前：

- `main` 与 `origin/main` 均位于提交 `595c9f0`。
- 远程仓库已切换到用户自己的 `hyzshua1230/easyinput-beatbox`。
- 工作区只有 `.understand-anything/` 本地分析缓存未跟踪。
- 该缓存不应提交到 Git。

本交接文档及本轮代码尚未提交。
