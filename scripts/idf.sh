#!/usr/bin/env bash
# Run an idf.py command for this project from Git Bash.
#
# IMPORTANT: idf.py refuses to run when MSYSTEM is set (it prints an "MSys/Mingw
# is no longer supported" warning and then skips main() entirely, exiting without
# doing anything). Here MSYSTEM cannot be removed from the environment at all --
# neither `unset` nor `env -u` survives into the child process -- so the fix is
# to launch idf.py through idf_run.py, which deletes the key inside os.environ.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

export IDF_PATH="C:/esp/v5.5.5/esp-idf"
export IDF_TOOLS_PATH="C:/Espressif/tools"
# Backslashes on purpose: idf.py compares this against sys.executable and would
# report a bogus "not from installed venv" warning if the separators differed.
export IDF_PYTHON_ENV_PATH='C:\Espressif\tools\python\v5.5.5\venv'
export IDF_COMPONENT_STORE="${TEMP:-/tmp}/easyinput-component-store"

# POSIX entries: bash builds PATH with ':' and MSYS rewrites it to Windows form
# (with ';') when it spawns a native binary. Hand-writing C:/... entries here
# instead would leave Python with a colon-separated PATH it cannot parse.
export PATH="/c/Espressif/tools/cmake/3.30.2/bin:/c/Espressif/tools/ninja/1.12.1:/c/Espressif/tools/python/v5.5.5/venv/Scripts:/c/Espressif/tools/xtensa-esp-elf/esp-14.2.0_20260121/xtensa-esp-elf/bin:$PATH"

IDF_PY="C:/Espressif/tools/python/v5.5.5/venv/Scripts/python.exe"

cd "$ROOT/firmware"

# MSYS would turn /d/... into D:\d\... for a native Windows binary, so hand
# python.exe a real Windows path.
RUNNER="$(cygpath -w "$ROOT/scripts/idf_run.py")"
exec "$IDF_PY" "$RUNNER" "$@"
