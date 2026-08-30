# Build the EasyInput Beatbox firmware on Windows.
#
# ESP-IDF 5.5.5 is installed via the EIM/eim installer: IDF itself lives at
# C:\esp\v5.5.5\esp-idf while toolchains live under C:\Espressif\tools and
# C:\Users\Thinkpad\.espressif\tools. The installer ships an env profile we
# dot-source instead of hand-rolling PATH entries.
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File scripts\build_firmware.ps1
#   powershell -ExecutionPolicy Bypass -File scripts\build_firmware.ps1 fullclean

param(
    [Parameter(Position = 0)]
    [ValidateSet('', 'fullclean', 'clean')]
    [string]$Action = ''
)

$ErrorActionPreference = 'Stop'

$ProjectRoot = Split-Path -Parent $PSScriptRoot
$FirmwareDir = Join-Path $ProjectRoot 'firmware'
$IdfProfile  = 'C:\Espressif\tools\Microsoft.v5.5.5.PowerShell_profile.ps1'

if (-not (Test-Path $IdfProfile)) {
    throw "ESP-IDF environment profile not found: $IdfProfile"
}

# The xtensa toolchain installed under ~/.espressif is not on the profile PATH.
$XtensaBin = Join-Path $env:USERPROFILE '.espressif\tools\xtensa-esp-elf\esp-14.2.0_20260121\xtensa-esp-elf\bin'

. $IdfProfile

if ((Test-Path $XtensaBin) -and ($env:PATH -notlike "*$XtensaBin*")) {
    $env:PATH = "$XtensaBin;$env:PATH"
}

# The led_strip driver is vendored in firmware/components, so no component
# registry lookup is needed. Pointing the store at a scratch dir keeps any
# accidental lookup from touching the shared cache.
$env:IDF_COMPONENT_STORE = Join-Path $env:TEMP 'easyinput-component-store'

Write-Host "IDF_PATH: $env:IDF_PATH" -ForegroundColor Cyan

Push-Location $FirmwareDir
try {
    if ($Action -eq 'fullclean') {
        Write-Host '>>> idf.py fullclean' -ForegroundColor Cyan
        if (Test-Path 'build') { Remove-Item -Recurse -Force 'build' }
    } elseif ($Action -eq 'clean') {
        Write-Host '>>> idf.py clean' -ForegroundColor Cyan
        & idf.py clean
        if ($LASTEXITCODE -ne 0) { throw "idf.py clean failed ($LASTEXITCODE)" }
    }

    Write-Host '>>> idf.py build' -ForegroundColor Cyan
    & idf.py build
    if ($LASTEXITCODE -ne 0) { throw "idf.py build failed ($LASTEXITCODE)" }

    $bin = Join-Path $FirmwareDir 'build\easyinput_beatbox.bin'
    if (Test-Path $bin) {
        $item = Get-Item $bin
        Write-Host ''
        Write-Host "OK  $($item.FullName)" -ForegroundColor Green
        Write-Host ("    {0:N0} bytes, {1}" -f $item.Length, $item.LastWriteTime) -ForegroundColor Green
    }
}
finally {
    Pop-Location
}
