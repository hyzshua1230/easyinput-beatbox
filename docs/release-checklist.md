# EasyInput Beatbox 发布检查清单

本文件是 v1.0-alpha 及后续版本的发布门禁。各文档职责如下：

- `README.md`：产品介绍、快速开始和最短命令入口。
- `docs/code-wiki.md`：系统架构、模块职责、协议和实现索引。
- `docs/development-handoff.md`：当前已完成能力、已验证证据和剩余风险。
- 本文件：每次发布前必须执行的检查、真机验收和签署记录。

## 1. 工作树与代码卫生

- [ ] `git status --short` 只包含本次发布范围内的修改。
- [ ] `git diff --check` 通过。
- [ ] 文本源文件使用 UTF-8 无 BOM。
- [ ] 文档不包含开发者机器的本机绝对路径。
- [ ] 新增脚本可以通过 `python -m py_compile`。
- [ ] 未提交 `firmware/build`、`app/dist`、串口日志或本地分析缓存。

## 2. 自动发布门禁

首次检出或锁文件变化后：

```bash
pnpm install --frozen-lockfile
```

统一执行：

```bash
python scripts/release_check.py
```

该命令依次运行：

1. `pnpm test`
2. `pnpm exec tsc --noEmit`
3. `pnpm build`
4. 本机存在 ESP-IDF 环境时构建 `firmware`

发布机器必须构建固件时使用：

```bash
python scripts/release_check.py --require-firmware
```

CI 的 `.github/workflows/ci.yml` 同样覆盖 Web tests、TypeScript、production build，
并使用 ESP-IDF 5.5.5 / `esp32s3` 构建固件。

## 3. 真机协议验证

刷机前必须重新扫描端口、读取芯片和 MAC，并取得本次明确授权。EasyInput V2.0
进入下载模式的操作是开机状态下短按并松开一次 BOOT；刷机后关机再开机恢复正常启动。

运行完整协议验证：

```bash
python scripts/verify_device.py COM6
```

验证项包括：

- [ ] 60 / 120 / 180 / 240 BPM 节拍误差在门限内。
- [ ] A/B、Fill、Swing、Click、Volume、Brightness 和 Live Pad 正常。
- [ ] 播放中 `save` 被拒绝，停止状态保存成功。
- [ ] 设备遥测和 uptime 正常。
- [ ] Quick Settings 修改后的 `vol` / `bright` 与 Web 共用同一设备状态。

完整断电再上电后执行：

```bash
python scripts/verify_device.py COM6 --check-prefs
```

- [ ] `run=0 vol=75 bright=25`，独立偏好从 NVS 恢复。
- [ ] 上电后 Quick Settings 从 NORMAL 开始。

也可以通过统一门禁调用真机脚本：

```bash
python scripts/release_check.py --device-port COM6
```

如果系统 Python 没有 pyserial，通过 `--device-python` 指向 ESP-IDF Python。

## 4. 实体交互验收

- [ ] NORMAL 下编码器旋转只调整 BPM。
- [ ] 编码器短按和 S8 都能 Play / Stop，且事件互不串扰。
- [ ] 长按 ≥800 ms 按 NORMAL → VOLUME → BRIGHTNESS → NORMAL 循环。
- [ ] 编码器按住旋转不修改 BPM、音量或亮度。
- [ ] VOLUME / BRIGHTNESS 每 detent 调整 5，范围钳位正确。
- [ ] 3 秒无编码器操作自动回 NORMAL。
- [ ] Fill > A/B > Quick Settings > BPM > Beat/Idle 灯效优先级正确。
- [ ] 亮度为 0 时仍保留极低系统提示。
- [ ] Web 修改设置时，当前 Quick Settings 模式的 5-LED 电平立即刷新。

## 5. 一小时稳定性

保持设备在正常播放状态，避免测试期间频繁写 NVS：

```bash
python scripts/soak_test.py COM6 --hours 1
```

脚本定期执行 `ping`，统计 `state`、`beat`、断连、stale、非法 JSON 和 BPM drift，
并安全轮换 Volume、Brightness、A/B、Fill、Swing。运行期间不发送 `save`；
结束时恢复初始运行参数。

- [ ] disconnects = 0。
- [ ] stale events = 0。
- [ ] malformed JSON = 0。
- [ ] BPM median drift ≤ 2%。
- [ ] 音频无卡顿，LED 与按键保持响应。

## 6. 发布签署

- [ ] `main` 上的目标提交已明确。
- [ ] 自动门禁日志已保存到发布记录。
- [ ] 真机型号、固件构建版本和验收日期已记录。
- [ ] 已知限制和未完成真机项已写入 `docs/development-handoff.md`。
- [ ] Tag 只指向已通过本清单的提交。
