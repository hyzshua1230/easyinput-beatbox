"""On-hardware verification for the flashed EasyInput Beatbox.

Two things this script has to get right, both learned the hard way:

1. Tempo must be measured from `beat` event frames. The `state` snapshot is only
   emitted at ~2 Hz, so deriving tempo from its `beat` field undersamples
   anything above ~120 BPM and reports nonsense (it showed 180 BPM as ~111).

2. `{"t":"mode","v":1}` must be sent before testing anything pattern related.
   The drum sequencer -- and with it pattern_poll_variation(), which applies
   pending A/B variation requests -- is gated on drum_mode in audio_click.c and
   defaults to off. Without it, A/B switching silently never happens.
"""

import json
import statistics
import sys
import time
from collections import Counter

import serial

PORT = sys.argv[1] if len(sys.argv) > 1 else ""
MODE = sys.argv[2] if len(sys.argv) > 2 else ""
BAUD = 115200
READ_TIMEOUT = 0.05
WRITE_TIMEOUT = 2.0


def send(ser, obj):
    ser.write((json.dumps(obj, separators=(",", ":")) + "\n").encode())


def collect(ser, seconds):
    frames = []
    buf = b""
    end = time.time() + seconds
    while time.time() < end:
        chunk = ser.read(4096)
        if not chunk:
            continue
        now = time.time()
        buf += chunk
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            text = line.decode("utf-8", "replace").strip()
            if not text.startswith("{"):
                continue
            try:
                obj = json.loads(text)
            except ValueError:
                continue
            frames.append((now, obj))
    return frames


def tempo_from(frames, kind, divisor=1.0):
    stamps = [ts for ts, o in frames if o.get("t") == kind]
    if len(stamps) < 4:
        return None, len(stamps)
    gaps = [b - a for a, b in zip(stamps, stamps[1:])]
    med = statistics.median(gaps)
    gaps = [g for g in gaps if 0.4 * med <= g <= 2.0 * med]
    if len(gaps) < 3:
        return None, len(stamps)
    return 60.0 / (statistics.fmean(gaps) * divisor), len(stamps)


def last_state(frames):
    states = [o for _, o in frames if o.get("t") == "state"]
    return states[-1] if states else {}


def run_case(ser, bpm, seconds=8.0):
    send(ser, {"t": "mode", "v": 1})          # drum layer on
    send(ser, {"t": "click", "v": 1})         # metronome layer on
    send(ser, {"t": "bpm", "v": bpm})
    time.sleep(0.35)                          # let stale frames drain
    send(ser, {"t": "start"})
    frames = collect(ser, seconds)

    kinds = Counter(o.get("t") for _, o in frames)
    beat_bpm, n_beat = tempo_from(frames, "beat")
    pos_bpm, n_pos = tempo_from(frames, "position", divisor=4.0)
    st = last_state(frames)

    print(f"[请求 {bpm} BPM] {seconds:.0f}s 收到 {len(frames)} 帧  {dict(kinds)}")
    print(f"    beat 事件 {n_beat:>3} 个 -> {f'{beat_bpm:7.2f} BPM' if beat_bpm else '   样本不足'}")
    print(f"    position   {n_pos:>3} 个 -> {f'{pos_bpm:7.2f} BPM' if pos_bpm else '   样本不足'}")
    print(f"    state: bpm={st.get('bpm')} run={st.get('run')} mode={st.get('mode')} "
          f"click={st.get('click')} swing={st.get('swing')} vol={st.get('vol')}")

    ref = beat_bpm or pos_bpm
    if ref and st.get("bpm") == bpm:
        err = abs(ref - bpm) / bpm * 100
        passed = err < 1.5
        print(f"    判定: {'PASS' if passed else 'FAIL'} (误差 {err:.2f}%)")
    else:
        passed = False
        print(f"    判定: FAIL (设备回报 bpm={st.get('bpm')} 与请求 {bpm} 不一致)")
    print()
    return passed


def check_field(ser, cmd, field, expected, label, settle=1.2):
    send(ser, cmd)
    time.sleep(settle)
    st = last_state(collect(ser, 1.5))
    got = st.get(field)
    ok = got == expected
    print(f"    {label:<22} -> {field}={got}  {'PASS' if ok else 'FAIL'}")
    return ok


def check_ack(ser, cmd, expected_cmd, label):
    send(ser, cmd)
    frames = collect(ser, 1.5)
    ack = next(
        (
            obj
            for _, obj in reversed(frames)
            if obj.get("t") == "ack" and obj.get("cmd") == expected_cmd
        ),
        None,
    )
    ok = bool(ack and ack.get("ok") == 1)
    print(f"    {label:<22} -> ack={ack}  {'PASS' if ok else 'FAIL'}")
    return ok


def check_save_rejected_while_running(ser):
    send(ser, {"t": "save"})
    frames = collect(ser, 1.5)
    ack = next(
        (
            obj
            for _, obj in reversed(frames)
            if obj.get("t") == "ack" and obj.get("cmd") == "save"
        ),
        None,
    )
    error = next(
        (
            obj
            for _, obj in reversed(frames)
            if obj.get("t") == "error" and obj.get("cmd") == "save"
        ),
        None,
    )
    ok = bool(
        ack
        and ack.get("ok") == 0
        and error
        and error.get("msg") == "transport_running"
    )
    print(f"    播放中拒绝 save         -> ack={ack} error={error}  {'PASS' if ok else 'FAIL'}")
    return ok


def check_saved_preferences():
    ser = serial.Serial(
        PORT,
        BAUD,
        timeout=READ_TIMEOUT,
        write_timeout=WRITE_TIMEOUT,
    )
    try:
        ser.reset_input_buffer()
        time.sleep(0.8)
        send(ser, {"t": "ping"})
        state = last_state(collect(ser, 2.0))
        ok = (
            state.get("run") == 0
            and state.get("vol") == 75
            and state.get("bright") == 25
        )
        print(f"=== EasyInput Beatbox 断电恢复验证 ({PORT}) ===")
        print(
            f"    run={state.get('run')} vol={state.get('vol')} "
            f"bright={state.get('bright')}  {'PASS' if ok else 'FAIL'}"
        )
        return 0 if ok else 1
    finally:
        ser.close()


def main():
    ser = serial.Serial(
        PORT,
        BAUD,
        timeout=READ_TIMEOUT,
        write_timeout=WRITE_TIMEOUT,
    )
    results = []
    try:
        ser.reset_input_buffer()
        time.sleep(0.8)
        print(f"=== EasyInput Beatbox 真机验证 ({PORT}) ===\n")

        print("--- 节拍精度（鼓机层 + 节拍器层同时开启）---")
        for bpm in (60, 120, 180, 240):
            results.append((f"{bpm} BPM", run_case(ser, bpm)))

        print("--- Pattern A/B（需先开启鼓机层）---")
        send(ser, {"t": "mode", "v": 1})
        send(ser, {"t": "bpm", "v": 120})
        send(ser, {"t": "start"})
        time.sleep(0.6)
        results.append(("A/B -> B", check_field(ser, {"t": "variation", "v": 1},
                                                "var", 1, "variation=1")))
        results.append(("A/B -> A", check_field(ser, {"t": "variation", "v": 0},
                                                "var", 0, "variation=0")))

        print("\n--- Fill / Swing / Click / Volume ---")
        results.append(("Fill 开", check_field(ser, {"t": "fill", "v": 1},
                                               "fill", 1, "fill=1")))
        results.append(("Fill 关", check_field(ser, {"t": "fill", "v": 0},
                                               "fill", 0, "fill=0")))
        results.append(("Swing 66", check_field(ser, {"t": "swing", "v": 66},
                                                "swing", 66, "swing=66")))
        results.append(("Swing 50", check_field(ser, {"t": "swing", "v": 50},
                                                "swing", 50, "swing=50")))
        results.append(("Click 关", check_field(ser, {"t": "click", "v": 0},
                                                "click", 0, "click=0")))
        results.append(("Click 开", check_field(ser, {"t": "click", "v": 1},
                                                "click", 1, "click=1")))
        results.append(("Volume 70", check_field(ser, {"t": "volume", "v": 70},
                                                 "vol", 70, "volume=70")))
        results.append(("Volume 100", check_field(ser, {"t": "volume", "v": 100},
                                                  "vol", 100, "volume=100")))
        results.append(("亮度 20%", check_field(ser, {"t": "brightness", "v": 20},
                                                "bright", 20, "brightness=20")))
        results.append(("亮度 100%", check_field(ser, {"t": "brightness", "v": 100},
                                                 "bright", 100, "brightness=100")))

        print("\n--- 设备遥测 ---")
        send(ser, {"t": "ping"})
        first = last_state(collect(ser, 1.5))
        time.sleep(1.1)
        second = last_state(collect(ser, 1.5))
        uptime_first = first.get("uptime_s")
        uptime_second = second.get("uptime_s")
        uptime_ok = (
            isinstance(uptime_first, int)
            and isinstance(uptime_second, int)
            and uptime_second > uptime_first
        )
        results.append(("Uptime 递增", uptime_ok))
        print(
            f"    uptime_s={uptime_first} -> {uptime_second}  "
            f"{'PASS' if uptime_ok else 'FAIL'}"
        )
        print(
            "    电源状态: "
            f"ext_power={second.get('ext_power')} charging={second.get('charging')} "
            f"bat_mv={second.get('bat_mv', '暂不可用')} "
            f"bat_pct={second.get('bat_pct', '暂不可用')}"
        )

        print("\n--- 播放期间禁止写 NVS ---")
        results.append(("播放中拒绝保存", check_save_rejected_while_running(ser)))

        print("\n--- Live Pad 鼓音（GM Channel 10）---")
        for name, note in (("Kick", 36), ("Snare", 38), ("Clap", 39),
                           ("Closed HH", 42), ("Open HH", 46), ("Rimshot", 37)):
            send(ser, {"t": "note", "n": note, "v": 127})
            time.sleep(0.18)
            print(f"    {name:<10} GM {note}  已发送")
        time.sleep(0.5)

        print("\n--- 停止 ---")
        send(ser, {"t": "stop"})
        time.sleep(1.0)
        st = last_state(collect(ser, 1.2))
        ok = st.get("run") == 0
        results.append(("Stop", ok))
        print(f"    run={st.get('run')}  {'PASS' if ok else 'FAIL'}")

        print("\n--- 当前作品持久化（仅停止状态允许）---")
        results.append(("NVS 保存 ACK", check_ack(
            ser, {"t": "save"}, "save", "save"
        )))

        print("\n--- Quick Settings 共享 RAM 状态 / 自动保存等待窗口 ---")
        results.append(("共享音量状态", check_field(
            ser, {"t": "volume", "v": 75}, "vol", 75, "volume=75"
        )))
        results.append(("共享亮度状态", check_field(
            ser, {"t": "brightness", "v": 25}, "bright", 25, "brightness=25"
        )))
        time.sleep(2.2)
        send(ser, {"t": "ping"})
        delayed = last_state(collect(ser, 1.5))
        delayed_ok = delayed.get("run") == 0 and delayed.get("vol") == 75 and delayed.get("bright") == 25
        results.append(("停止后 RAM 状态", delayed_ok))
        print(
            f"    run={delayed.get('run')} vol={delayed.get('vol')} "
            f"bright={delayed.get('bright')}  {'PASS' if delayed_ok else 'FAIL'}"
        )
        print(
            "    请完整断电再上电，然后执行：\n"
            f"    python scripts/verify_device.py {PORT} --check-prefs"
        )

        print("\n" + "=" * 46)
        passed = sum(1 for _, v in results if v)
        for label, v in results:
            print(f"  {'PASS' if v else 'FAIL'}  {label}")
        print(f"===== 合计 {passed}/{len(results)} 项通过 =====")
        return 0 if passed == len(results) else 1
    finally:
        ser.close()


if __name__ == "__main__":
    if not PORT or MODE not in ("", "--check-prefs"):
        print(
            "用法：\n"
            "  python scripts/verify_device.py COM6\n"
            "  python scripts/verify_device.py COM6 --check-prefs"
        )
        sys.exit(2)
    if MODE == "--check-prefs":
        sys.exit(check_saved_preferences())
    sys.exit(main())
