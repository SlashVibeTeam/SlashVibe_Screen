param(
    [string]$AppPort = "",
    [string]$LogPort = "COM15",
    [int]$HoldBootDelaySeconds = 6,
    [string]$AppVidPid = "303A:40A2",
    [int]$CaptureSeconds = 12
)

$ErrorActionPreference = "Stop"

$ScriptDir = Join-Path $PSScriptRoot "../creator_tools/device"
$Python = "D:\Espressif\python_env\idf5.5_py3.14_env\Scripts\python.exe"
$SendScript = Join-Path $ScriptDir "send_svdbg.ps1"
$ReadScript = Join-Path $ScriptDir "read_serial_log.ps1"
$DecodeScript = Join-Path $ScriptDir "decode_boot_mode.ps1"

foreach ($DeviceScript in @($SendScript, $ReadScript, $DecodeScript)) {
    if (-not (Test-Path -LiteralPath $DeviceScript -PathType Leaf)) {
        throw "This test requires the local maintainer tools under creator_tools/device."
    }
}

function Get-AppPort {
    $port = & $Python -c "import serial.tools.list_ports as lp; vidpid='VID:PID=$AppVidPid'; ports=[p.device for p in lp.comports() if vidpid in (p.hwid or '')]; print(ports[0] if ports else '')"
    return $port.Trim()
}

if (-not $AppPort) {
    $AppPort = Get-AppPort
}

if (-not $AppPort) {
    Write-Host "No app CDC port found. The current old firmware is needed for software-restart sampling."
    exit 1
}

Write-Host "BOOT sampling test"
Write-Host "App CDC : $AppPort"
Write-Host "UART log: $LogPort"
Write-Host ""
Write-Host "Hold BOOT now. Keep BOOT held until the script prints the decoded boot mode."
Write-Host "The script will send SVDBG:RESTART after $HoldBootDelaySeconds seconds."
Start-Sleep -Seconds $HoldBootDelaySeconds

$job = Start-Job -ScriptBlock {
    param($ReadScriptPath, $PortName, $ReadSeconds)
    powershell.exe -NoProfile -ExecutionPolicy Bypass -File $ReadScriptPath -Port $PortName -Seconds $ReadSeconds 2>&1
} -ArgumentList $ReadScript, $LogPort, $CaptureSeconds

Start-Sleep -Milliseconds 300
try {
    powershell.exe -NoProfile -ExecutionPolicy Bypass -File $SendScript -Port $AppPort -Command "RESTART" -ReadSeconds 1 2>&1
} catch {
    Write-Host "RESTART_SEND_ERROR $($_.Exception.Message)"
}

$log = Receive-Job -Job $job -Wait -AutoRemoveJob -ErrorAction Continue 2>&1 | Out-String
Write-Host $log

if ($log -notmatch "boot:0x[0-9a-fA-F]+") {
    Write-Host "FAIL no boot:0x... field captured"
    exit 2
}

Write-Host ""
Write-Host "== Decoded boot mode =="
$decode = powershell.exe -NoProfile -ExecutionPolicy Bypass -File $DecodeScript -Text $log 2>&1 | Out-String
Write-Host $decode

if ($decode -match "class=SPI_FAST_FLASH_BOOT") {
    Write-Host "FAIL BOOT was not sampled as a download-mode strap."
    Write-Host "Measure GPIO35/BOOT at the ESP32-P4 module side while BOOT is held and RST is released."
    exit 3
}

if ($decode -match "DOWNLOAD_BOOT") {
    Write-Host "PASS decoded a download-mode strap. Now check for ROM USB port or run UART chip_id probe."
    exit 0
}

Write-Host "WARN decoded boot mode is not fast flash, but not a known download pattern."
exit 4
