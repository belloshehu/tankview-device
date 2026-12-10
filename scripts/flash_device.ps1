<#
.SYNOPSIS
    Flash TankView 2.0 firmware (and optionally the 192 KiB webui LittleFS image)
    using the exact partition offsets from partitions/tankview_4mb.csv.

.DESCRIPTION
    PlatformIO's built-in Arduino-ESP32 upload target hardcodes boot_app0 at 0x0E000
    (inside TankView's 32 KiB NVS partition) and app0 at 0x10000 instead of 0x20000,
    and uploadfs writes to the last spiffs partition (datafs at 0x390000) instead of
    webui (0x360000). This helper flashes ONLY the exact approved offsets (HW-DEF-06)
    without ever overwriting nvs (0x9000..0x10FFF) or datafs (0x390000..0x3EFFFF).

.EXAMPLE
    .\scripts\flash_device.ps1 -Env esp32dev_prod_wifi -Port COM3 -IncludeWebUi
#>
param(
    [Parameter(Mandatory = $false)]
    [ValidateSet("esp32dev_prod_wifi", "esp32dev_prod_connected", "esp32dev_hwtest", "esp32dev_staging", "esp32dev")]
    [string]$Env = "esp32dev_prod_wifi",

    [Parameter(Mandatory = $true)]
    [string]$Port,

    [switch]$IncludeWebUi,
    [switch]$FirmwareOnly,
    [switch]$SkipBuild,
    [int]$Baud = 460800
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
$Pio = Join-Path $env:USERPROFILE ".platformio\penv\Scripts\pio.exe"
$Py = Join-Path $env:USERPROFILE ".platformio\penv\Scripts\python.exe"
$Pkgs = Join-Path $env:USERPROFILE ".platformio\packages"
$Esptool = Join-Path $Pkgs "tool-esptoolpy\esptool.py"
$MkLfs = Join-Path $Pkgs "tool-mklittlefs\mklittlefs.exe"
$BootApp0 = Join-Path $Pkgs "framework-arduinoespressif32\tools\partitions\boot_app0.bin"
$BuildDir = Join-Path $RepoRoot ".pio\build\$Env"

Push-Location $RepoRoot
try {
    if (-not $SkipBuild) {
        Write-Host "[flash_device] Building environment '$Env'..."
        & $Pio run -e $Env
        if ($LASTEXITCODE -ne 0) { throw "PlatformIO build failed with code $LASTEXITCODE" }
    }

    $flashArgs = @(
        "--chip", "esp32",
        "--port", $Port,
        "--baud", "$Baud",
        "--before", "default_reset",
        "--after", "hard_reset",
        "write_flash", "-z",
        "--flash_mode", "dio",
        "--flash_freq", "40m",
        "--flash_size", "4MB"
    )

    if (-not $FirmwareOnly) {
        $flashArgs += @(
            "0x1000",  (Join-Path $BuildDir "bootloader.bin"),
            "0x8000",  (Join-Path $BuildDir "partitions.bin"),
            "0x11000", $BootApp0
        )
    }

    $flashArgs += @("0x20000", (Join-Path $BuildDir "firmware.bin"))

    if ($IncludeWebUi) {
        $webuiBin = Join-Path $BuildDir "webui.bin"
        Write-Host "[flash_device] Packing 192 KiB webui LittleFS image from data/..."
        & $MkLfs -c (Join-Path $RepoRoot "data") -p 256 -b 4096 -s 196608 $webuiBin
        if ($LASTEXITCODE -ne 0) { throw "mklittlefs failed with code $LASTEXITCODE" }
        $flashArgs += @("0x360000", $webuiBin)
    }

    Write-Host "[flash_device] Flashing exact TankView 4 MiB offsets on $Port (NVS & datafs untouched)..."
    & $Py $Esptool @flashArgs
    if ($LASTEXITCODE -ne 0) { throw "esptool.py failed with code $LASTEXITCODE" }
    Write-Host "[flash_device] Done."
} finally {
    Pop-Location
}
