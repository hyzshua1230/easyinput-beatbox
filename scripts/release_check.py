"""Run the repeatable EasyInput Beatbox release gate."""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WINDOWS_IDF_PROFILE = Path(r"C:\Espressif\tools\Microsoft.v5.5.5.PowerShell_profile.ps1")


@dataclass(frozen=True)
class Step:
    name: str
    command: list[str]


def executable(name: str) -> str:
    resolved = shutil.which(name)
    if resolved is None:
        raise RuntimeError(f"找不到命令：{name}")
    return resolved


def firmware_step() -> Step | None:
    if os.name == "nt":
        wrapper = ROOT / "scripts" / "build_firmware.ps1"
        powershell = shutil.which("powershell") or shutil.which("pwsh")
        if powershell and wrapper.exists() and WINDOWS_IDF_PROFILE.exists():
            return Step(
                "ESP-IDF 5.5.5 firmware build",
                [
                    powershell,
                    "-NoLogo",
                    "-NoProfile",
                    "-ExecutionPolicy",
                    "Bypass",
                    "-File",
                    str(wrapper),
                ],
            )
        return None

    idf_py = shutil.which("idf.py")
    if idf_py:
        return Step(
            "ESP-IDF firmware build",
            [idf_py, "-C", str(ROOT / "firmware"), "build"],
        )
    return None


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--skip-firmware",
        action="store_true",
        help="跳过固件构建，即使本机存在 ESP-IDF 环境",
    )
    parser.add_argument(
        "--require-firmware",
        action="store_true",
        help="本机没有可用 ESP-IDF 环境时判定失败",
    )
    parser.add_argument(
        "--device-port",
        metavar="PORT",
        help="Web/固件检查通过后，可选运行 verify_device.py",
    )
    parser.add_argument(
        "--device-python",
        type=Path,
        default=Path(sys.executable),
        help="运行 verify_device.py 的 Python；默认使用当前解释器",
    )
    parser.add_argument(
        "--check-prefs",
        action="store_true",
        help="设备验证使用断电恢复只读模式；需要同时提供 --device-port",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    if args.check_prefs and not args.device_port:
        print("ERROR: --check-prefs 需要同时提供 --device-port", file=sys.stderr)
        return 2

    try:
        pnpm = executable("pnpm")
    except RuntimeError as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 2

    steps = [
        Step("Web tests", [pnpm, "test"]),
        Step(
            "TypeScript typecheck",
            [pnpm, "exec", "tsc", "--noEmit"],
        ),
        Step("Web production build", [pnpm, "build"]),
    ]

    if not args.skip_firmware:
        firmware = firmware_step()
        if firmware is not None:
            steps.append(firmware)
        elif args.require_firmware:
            print("ERROR: 未发现可用 ESP-IDF 构建环境", file=sys.stderr)
            return 2
        else:
            print("SKIP: 未发现可用 ESP-IDF 构建环境", flush=True)

    if args.device_port:
        device_python = args.device_python.resolve()
        if not device_python.exists():
            print(f"ERROR: 设备验证 Python 不存在：{device_python}", file=sys.stderr)
            return 2
        command = [
            str(device_python),
            str(ROOT / "scripts" / "verify_device.py"),
            args.device_port,
        ]
        if args.check_prefs:
            command.append("--check-prefs")
        steps.append(Step("On-hardware verification", command))

    failed: list[str] = []
    for index, step in enumerate(steps, start=1):
        print(f"\n[{index}/{len(steps)}] {step.name}", flush=True)
        print(">", subprocess.list2cmdline(step.command), flush=True)
        result = subprocess.run(step.command, cwd=ROOT, check=False)
        if result.returncode == 0:
            print(f"PASS: {step.name}")
        else:
            print(f"FAIL: {step.name} (exit {result.returncode})")
            failed.append(step.name)

    print("\nRelease check summary")
    if failed:
        for name in failed:
            print(f"- FAIL: {name}")
        return 1

    for step in steps:
        print(f"- PASS: {step.name}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
