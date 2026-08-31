"""Long-running USB Serial soak test for EasyInput Beatbox."""

from __future__ import annotations

import argparse
import json
import statistics
import sys
import time
from dataclasses import dataclass, field
from typing import Any

try:
    import serial
    from serial import SerialException
except ImportError as error:
    print("ERROR: 缺少 pyserial；请使用 ESP-IDF Python 环境运行。", file=sys.stderr)
    raise SystemExit(2) from error


@dataclass
class Metrics:
    frames: int = 0
    states: int = 0
    beats: int = 0
    pings: int = 0
    actions: int = 0
    disconnects: int = 0
    stale_events: int = 0
    malformed_json: int = 0
    beat_bpms: list[float] = field(default_factory=list)


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", help="串口，例如 COM6 或 /dev/cu.usbmodem101")
    parser.add_argument("--hours", type=float, default=1.0, help="运行时长，默认 1 小时")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--bpm", type=int, default=120)
    parser.add_argument("--ping-interval", type=float, default=5.0)
    parser.add_argument("--action-interval", type=float, default=30.0)
    parser.add_argument("--report-interval", type=float, default=60.0)
    parser.add_argument("--stale-seconds", type=float, default=10.0)
    parser.add_argument("--max-drift-pct", type=float, default=2.0)
    return parser.parse_args()


def encode(command: dict[str, Any]) -> bytes:
    return (json.dumps(command, separators=(",", ":")) + "\n").encode()


def send(port: serial.Serial, command: dict[str, Any]) -> None:
    port.write(encode(command))


def open_port(args: argparse.Namespace) -> serial.Serial:
    return serial.Serial(
        args.port,
        args.baud,
        timeout=0.1,
        write_timeout=2.0,
    )


def percentile(values: list[float], percentile_value: float) -> float:
    ordered = sorted(values)
    index = min(len(ordered) - 1, round((len(ordered) - 1) * percentile_value))
    return ordered[index]


def print_report(metrics: Metrics, elapsed: float, expected_bpm: float) -> None:
    drift = [
        abs(value - expected_bpm) / expected_bpm * 100.0
        for value in metrics.beat_bpms
    ]
    median_drift = statistics.median(drift) if drift else float("nan")
    print(
        f"[{elapsed:7.1f}s] frames={metrics.frames} state={metrics.states} "
        f"beat={metrics.beats} ping={metrics.pings} actions={metrics.actions} "
        f"disconnect={metrics.disconnects} stale={metrics.stale_events} "
        f"malformed={metrics.malformed_json} median_drift={median_drift:.3f}%"
    )


def main() -> int:
    args = parse_args()
    if args.hours <= 0:
        print("ERROR: --hours 必须大于 0", file=sys.stderr)
        return 2
    if not 60 <= args.bpm <= 240:
        print("ERROR: --bpm 必须在 60..240", file=sys.stderr)
        return 2

    duration = args.hours * 3600.0
    metrics = Metrics()
    port: serial.Serial | None = None
    buffer = bytearray()
    original_state: dict[str, Any] | None = None
    latest_state: dict[str, Any] | None = None
    last_beat_at: float | None = None
    last_frame_at = time.monotonic()
    stale_active = False
    disconnected_active = False
    interrupted = False

    actions = [
        {"t": "volume", "v": 70},
        {"t": "brightness", "v": 35},
        {"t": "variation", "v": 1},
        {"t": "fill", "v": 1},
        {"t": "fill", "v": 0},
        {"t": "swing", "v": 66},
        {"t": "volume", "v": 95},
        {"t": "brightness", "v": 80},
        {"t": "variation", "v": 0},
        {"t": "swing", "v": 50},
    ]
    action_index = 0

    started_at = time.monotonic()
    next_ping_at = started_at
    next_action_at = started_at + args.action_interval
    next_report_at = started_at + args.report_interval

    try:
        port = open_port(args)
        port.reset_input_buffer()
        send(port, {"t": "ping"})

        state_deadline = time.monotonic() + 3.0
        while time.monotonic() < state_deadline and original_state is None:
            chunk = port.read(4096)
            if not chunk:
                continue
            buffer.extend(chunk)
            while b"\n" in buffer:
                raw, _, remainder = buffer.partition(b"\n")
                buffer = bytearray(remainder)
                text = raw.decode("utf-8", "replace").strip()
                if not text.startswith("{"):
                    continue
                try:
                    frame = json.loads(text)
                except ValueError:
                    metrics.malformed_json += 1
                    continue
                if frame.get("t") == "state":
                    original_state = frame
                    latest_state = frame
                    break

        if original_state is None:
            print("ERROR: 3 秒内未收到设备 state", file=sys.stderr)
            return 1

        for command in (
            {"t": "mode", "v": 1},
            {"t": "click", "v": 1},
            {"t": "bpm", "v": args.bpm},
            {"t": "start"},
        ):
            send(port, command)

        print(
            f"EasyInput soak test: port={args.port} duration={duration:.0f}s "
            f"bpm={args.bpm}"
        )

        while time.monotonic() - started_at < duration:
            now = time.monotonic()
            try:
                if port is None or not port.is_open:
                    port = open_port(args)
                    disconnected_active = False
                    buffer.clear()
                    last_beat_at = None
                    for command in (
                        {"t": "mode", "v": 1},
                        {"t": "click", "v": 1},
                        {"t": "bpm", "v": args.bpm},
                        {"t": "start"},
                    ):
                        send(port, command)

                if now >= next_ping_at:
                    send(port, {"t": "ping"})
                    metrics.pings += 1
                    next_ping_at = now + args.ping_interval

                if now >= next_action_at:
                    send(port, actions[action_index])
                    metrics.actions += 1
                    action_index = (action_index + 1) % len(actions)
                    next_action_at = now + args.action_interval

                chunk = port.read(4096)
            except (SerialException, OSError) as error:
                print(f"WARN: serial disconnect: {error}")
                if not disconnected_active:
                    metrics.disconnects += 1
                    disconnected_active = True
                if port is not None:
                    try:
                        port.close()
                    except SerialException:
                        pass
                port = None
                time.sleep(1.0)
                continue

            if chunk:
                buffer.extend(chunk)
                last_frame_at = now
                stale_active = False
            elif now - last_frame_at >= args.stale_seconds and not stale_active:
                metrics.stale_events += 1
                stale_active = True

            while b"\n" in buffer:
                raw, _, remainder = buffer.partition(b"\n")
                buffer = bytearray(remainder)
                text = raw.decode("utf-8", "replace").strip()
                if not text.startswith("{"):
                    continue
                try:
                    frame = json.loads(text)
                except ValueError:
                    metrics.malformed_json += 1
                    continue

                metrics.frames += 1
                frame_type = frame.get("t")
                if frame_type == "state":
                    metrics.states += 1
                    latest_state = frame
                elif frame_type == "beat":
                    metrics.beats += 1
                    if last_beat_at is not None:
                        interval = now - last_beat_at
                        if 0.15 <= interval <= 1.2:
                            metrics.beat_bpms.append(60.0 / interval)
                    last_beat_at = now

            if now >= next_report_at:
                print_report(metrics, now - started_at, float(args.bpm))
                next_report_at = now + args.report_interval
    except KeyboardInterrupt:
        interrupted = True
        print("\nInterrupted by user.")
    except (SerialException, OSError) as error:
        print(f"ERROR: 无法打开或使用串口 {args.port}: {error}", file=sys.stderr)
        return 2
    finally:
        if port is not None and port.is_open and original_state is not None:
            restore_commands = [
                {"t": "fill", "v": 0},
                {"t": "volume", "v": original_state.get("vol", 100)},
                {"t": "brightness", "v": original_state.get("bright", 100)},
                {"t": "swing", "v": original_state.get("swing", 50)},
                {"t": "variation", "v": original_state.get("var", 0)},
                {"t": "click", "v": original_state.get("click", 1)},
                {"t": "mode", "v": original_state.get("mode", 0)},
                {"t": "bpm", "v": original_state.get("bpm", 120)},
                {"t": "continue" if original_state.get("run") else "stop"},
            ]
            for command in restore_commands:
                try:
                    send(port, command)
                except (SerialException, OSError):
                    break
            port.close()

    elapsed = time.monotonic() - started_at
    print_report(metrics, elapsed, float(args.bpm))
    expected_bpm = float(args.bpm)
    drift = [
        abs(value - expected_bpm) / expected_bpm * 100.0
        for value in metrics.beat_bpms
    ]
    median_drift = statistics.median(drift) if drift else float("inf")
    p95_drift = percentile(drift, 0.95) if drift else float("inf")

    print("\nSoak summary")
    print(f"- disconnects: {metrics.disconnects}")
    print(f"- stale events: {metrics.stale_events}")
    print(f"- malformed JSON: {metrics.malformed_json}")
    print(f"- states: {metrics.states}")
    print(f"- beats: {metrics.beats}")
    print(f"- BPM median drift: {median_drift:.3f}%")
    print(f"- BPM p95 drift: {p95_drift:.3f}%")
    if latest_state is not None:
        print(
            f"- last state: run={latest_state.get('run')} bpm={latest_state.get('bpm')} "
            f"vol={latest_state.get('vol')} bright={latest_state.get('bright')}"
        )

    if interrupted:
        return 130
    passed = (
        metrics.disconnects == 0
        and metrics.stale_events == 0
        and metrics.malformed_json == 0
        and metrics.states > 0
        and metrics.beats > 3
        and median_drift <= args.max_drift_pct
    )
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
