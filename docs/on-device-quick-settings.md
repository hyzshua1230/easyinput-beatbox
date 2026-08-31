# On-device Quick Settings

## 产品交互

Quick Settings 只占用编码器按压与旋转，不改变 S1～S8 的既有演奏功能：

| 操作 | NORMAL | VOLUME | BRIGHTNESS |
| --- | --- | --- | --- |
| 编码器旋转 | BPM ±1 | 音量 ±5 | 亮度 ±5 |
| 编码器短按 | Play / Stop | Play / Stop | Play / Stop |
| 编码器长按 ≥800 ms | 进入 VOLUME | 切换 BRIGHTNESS | 回到 NORMAL |
| S1～S6 | 鼓 Pad | 不变 | 不变 |
| S7 短按 / 长按 | A/B / Fill | 不变 | 不变 |
| S8 | Play / Stop | 不变 | 不变 |

设置模式在编码器 3 秒无操作后自动回到 NORMAL；编码器旋转、短按或再次长按都会刷新活动时间。编码器按住期间，PCNT 产生的旋转量会被消费，不会修改 BPM、音量或亮度；长按释放也不会额外触发短按。S8 不刷新 Quick Settings 的超时。

编码器按压（GPIO18）与 S8（GPIO48）使用独立的消抖和事件状态，不能再通过 OR 合并。板级 GPIO 属于 EasyInput V2.0 / ESP32-S3R8 硬件基线，编码器 A/B 为 GPIO17/16。

## 状态与持久化

- 音量仍使用现有 `vol` 状态（0～127），亮度仍使用现有 `bright` 状态（0～100）；板端与 Web 都通过同一组运行时 setter 更新，随后由 `state` 回传。
- 音量和亮度的设备偏好独立保存在 NVS `prefs/device`，记录包含 Magic、Version、Size 和两个字节的 payload。
- 启动时优先读取独立偏好；没有独立偏好时回退到旧版 `beatbox/project` 中的音量和亮度字段，因此升级不会丢失旧设置。
- 调节先在 RAM 中立即生效。播放期间不执行自动偏好写入；停止后连续 2 秒没有修改才写入 NVS。
- Web 的显式 `save` 只在停止状态下保存当前作品快照并同步独立设备偏好；播放中在任何 NVS 写入前返回失败。Quick Settings 模式本身不会保存，重新上电始终从 NORMAL 开始。

## LED 反馈

设置显示使用 5 颗串联 WS2812 的 RGB 颜色电平条：音量使用冷色系，亮度使用暖色系；1～20%、21～40%、41～60%、61～80%、81～100% 分别点亮 1～5 颗。0% 只保留第一颗的极低提示。

渲染优先级保持为：

```text
Fill > A/B > Quick Settings > BPM preview > Beat flow / Idle
```

亮度设为 0 时，设置反馈和停止状态仍保留极低系统提示；这不是把用户亮度改回非零值。GPIO8 是 LED、麦克风和扬声器共用的高有效电源域，Quick Settings 不会自行切断它。

## 自动化与人工验收

自动化命令检查分两阶段进行：

```bash
# 第一阶段：验证运行时状态，并在停止后把测试偏好设置为 vol=75、bright=25
python scripts/verify_device.py COM6

# 完整断电再上电后执行；此模式只回读，不会先修改待验证状态
python scripts/verify_device.py COM6 --check-prefs
```

第一阶段等待 2 秒后的回读只证明 RAM 状态仍正确，不能单独证明 NVS 已写入；第二阶段断电恢复通过才构成持久化闭环。下面项目必须在实板上完成：

1. 上电后编码器旋转只改变 BPM，范围仍为 60～240。
2. 编码器短按分别可以 Play、Stop；短按事件不与 S8 串扰。
3. 编码器按住并旋转，BPM 不变；长按 800 ms 左右只切换一次模式。
4. 长按依次进入 VOLUME、BRIGHTNESS、NORMAL；每次进入模式显示当前值。
5. VOLUME 旋转每个 detent 改变 5，范围正确钳位到 0～127，BPM 不变。
6. BRIGHTNESS 旋转每个 detent 改变 5，范围正确钳位到 0～100。
7. 设置模式短按仍然 Play / Stop，S1～S6 鼓音不变。
8. S7 短按仍切换 A/B，长按仍启用 Fill；Fill 显示优先于设置显示。
9. S8 单独按下仍 Play / Stop；同时观察串口 `key` 事件没有把编码器按压当成 S8。
10. 3 秒无编码器操作后回到 NORMAL；设置模式短按会重新计时，S8 不会，超时后的下一次旋转重新改变 BPM。
11. 五颗 RGB 灯能区分音量与亮度，并正确显示 0～5 颗电平；亮度为 0 时仍可见极低提示。
12. 播放中连续调节音量/亮度，音频无卡顿；停止后等待至少 2 秒再断电。
13. 完整断电再上电，执行 `--check-prefs`，确认音量 75、亮度 25 从 NVS 恢复；上电模式仍为 NORMAL。
14. Web 修改 `vol` / `bright` 后，板端状态立即回传；板端 Quick Settings 修改后，Web 滑块也随 `state` 更新。

真机烧录与恢复必须遵守当前板的 BOOT 约定：开机时短按并松开 BOOT 进入下载，完成后关机再开机恢复正常启动；不要使用“按住 BOOT 再上电”的旧流程。烧录不是本文件自动化测试的一部分。

## 2026-08-31 真机验收结果

- ESP-IDF 5.5.5 / ESP32-S3 固件构建和烧录成功，Bootloader、分区表与应用镜像均通过写入校验。
- `python scripts/verify_device.py COM6`：23 / 23 项通过，覆盖 60～240 BPM、A/B、Fill、Swing、Click、音量、亮度、运输、遥测、播放中拒绝保存和停止状态保存。
- 完整断电再上电后执行 `--check-prefs`：`run=0 vol=75 bright=25`，独立偏好 NVS 恢复通过。
- 人工确认 On-device Quick Settings 功能正常：编码器长按模式切换、音量/亮度旋转调节、S8 运输控制、3 秒超时及 RGB 电平反馈符合本文件定义。
- Web 页面启动正常，设备状态通过现有 `vol` / `bright` 字段回读；本次验收未改变板端与 Web 的状态权威规则。
