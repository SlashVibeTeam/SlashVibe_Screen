<#
.SYNOPSIS
Build the current Screen worktree with the V7 default and ESP-IDF 5.5.4.
.EXAMPLE
./tools/firmware/build_profile.ps1 -DirtyOwner "P4 RX compatibility"
.EXAMPLE
./tools/firmware/build_profile.ps1 -Profile v6 -ConfigureOnly -DirtyOwner "V6 configuration"
.NOTES
This is a worktree build, not a release qualification or flashing entry point.
Both application slots are 8128 KiB. Use standard ESP-IDF ROM flashing
for a single board or consult the maintainer workflow for batch provisioning.
#>
[CmdletBinding()]
param(
    [ValidateSet("v6", "v7")][string]$Profile = "v7",
    [string]$IdfPath = $env:IDF_PATH,
    [string]$IdfPythonEnvPath = $env:IDF_PYTHON_ENV_PATH,
    [string]$DirtyOwner,
    [switch]$ConfigureOnly,
    [switch]$DryRun
)

$ErrorActionPreference = "Stop"
$Profile = $Profile.ToLowerInvariant()
$ProjectRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$BuildDir = Join-Path $ProjectRoot ".build/idf-v5.5.4-real-$Profile"
$ConfigPath = Join-Path $BuildDir "sdkconfig"
$Defaults = "sdkconfig.defaults"
if ($Profile -eq "v6") { $Defaults += ";sdkconfig.defaults.v6" }
$IdfArgs = @("-B", $BuildDir, "-D", "SV_BOARD=$Profile", "-D", "SDKCONFIG=$ConfigPath", "-D", "SDKCONFIG_DEFAULTS=$Defaults")

function Assert-ProfileConfig {
    if (!(Test-Path -LiteralPath $ConfigPath)) { return }
    $config = Get-Content -LiteralPath $ConfigPath -Raw
    if ($config -notmatch "(?m)^CONFIG_SLASHVIBE_BOARD_REAL_$($Profile.ToUpperInvariant())_BOE_3_97_NO_SMALL=y\r?$" -or
        $config -notmatch '(?m)^CONFIG_SLASHVIBE_MIC_CONTROL_ENABLE=y\r?$' -or
        $config -notmatch '(?m)^CONFIG_SLASHVIBE_MIC_AC710_COMPAT=y\r?$') {
        throw "Cached sdkconfig does not match profile $Profile (including MicControl/AC710): $ConfigPath"
    }
    if ($config -notmatch '(?m)^CONFIG_USB_HOST_DWC_DMA_CAP_MEMORY_IN_PSRAM=y\r?$') {
        throw "Cached $($Profile.ToUpper()) sdkconfig is missing native USB DMA PSRAM (CONFIG_USB_HOST_DWC_DMA_CAP_MEMORY_IN_PSRAM=y): $ConfigPath"
    }
    if ($config -match '(?m)^CONFIG_SLASHVIBE_MIC_I2S_48K_INPUT=y\r?$') {
        throw "Cached $($Profile.ToUpper()) sdkconfig selects 48 kHz; the one-transmitter RX profile requires 32 kHz: $ConfigPath"
    }
    $enablePin, $faultPin = if ($Profile -eq "v7") { 32, 33 } else { 25, 24 }
    if ($config -notmatch "(?m)^CONFIG_SLASHVIBE_POGO_EN_GPIO=$enablePin\r?$" -or
        $config -notmatch "(?m)^CONFIG_SLASHVIBE_POGO_FAULT_GPIO=$faultPin\r?$") {
        throw "Cached $Profile sdkconfig requires POGO_EN=$enablePin and POGO_FAULT=$faultPin in $ConfigPath"
    }
    if ($config -match '(?m)^CONFIG_(USJ_ENABLE_USB_SERIAL_JTAG|ESP_CONSOLE_USB_SERIAL_JTAG_ENABLED)=y\r?$') {
        throw "Cached $Profile sdkconfig must disable USB Serial/JTAG on GPIO24/25 in $ConfigPath"
    }
}

foreach ($path in @((Join-Path $ProjectRoot ".build"), $BuildDir, $ConfigPath)) {
    if ((Test-Path -LiteralPath $path) -and
        ((Get-Item -LiteralPath $path -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Build paths must not be links: $path"
    }
}
Assert-ProfileConfig
$commit = (& git -C $ProjectRoot rev-parse HEAD | Out-String).Trim()
if ($LASTEXITCODE -ne 0) { throw "Cannot identify source commit." }
$branch = (& git -C $ProjectRoot branch --show-current | Out-String).Trim()
if ($LASTEXITCODE -ne 0) { throw "Cannot identify source branch." }
$status = (& git -C $ProjectRoot status --porcelain | Out-String).Trim()
if ($LASTEXITCODE -ne 0) { throw "Cannot identify source state." }
if ($status -and [string]::IsNullOrWhiteSpace($DirtyOwner)) { throw "A dirty worktree requires -DirtyOwner to identify this build's changes." }
$partitionHash = (Get-FileHash -LiteralPath (Join-Path $ProjectRoot "partitions.csv") -Algorithm SHA256).Hash.ToLower()
if (!$IdfPath) {
    if (!$env:IDF_TOOLS_PATH) { throw "Set IDF_PATH, IDF_TOOLS_PATH, or pass -IdfPath." }
    $IdfPath = Join-Path $env:IDF_TOOLS_PATH "frameworks/esp-idf-v5.5.4"
}
$plan = [ordered]@{
    repository = $ProjectRoot; branch = $branch; commit = $commit; dirty = [bool]$status; dirty_owner = $DirtyOwner
    profile = $Profile; partition_sha256 = $partitionHash; idf_path = $IdfPath
    build_dir = $BuildDir; sdkconfig = $ConfigPath; sdkconfig_defaults = $Defaults
    configure_arguments = @($IdfArgs) + @("reconfigure")
    build_arguments = @(if (!$ConfigureOnly) { @($IdfArgs) + @("build") })
}
$plan | ConvertTo-Json -Depth 3
if ($DryRun) { return }

$IdfPath = (Resolve-Path -LiteralPath $IdfPath).Path
if (!(Test-Path -LiteralPath (Join-Path $IdfPath "export.ps1"))) { throw "Missing ESP-IDF export.ps1: $IdfPath" }
if (!$IdfPythonEnvPath -and $env:IDF_TOOLS_PATH) {
    $environments = @(Get-ChildItem -LiteralPath (Join-Path $env:IDF_TOOLS_PATH "python_env") -Directory |
        Where-Object { $_.Name -like 'idf5.5_py*_env' -and (Test-Path -LiteralPath (Join-Path $_.FullName "Scripts/python.exe")) })
    if ($environments.Count -eq 1) { $IdfPythonEnvPath = $environments[0].FullName }
}
if (!$IdfPythonEnvPath) { throw "Select an installed IDF 5.5 environment with -IdfPythonEnvPath." }
$env:IDF_PYTHON_ENV_PATH = (Resolve-Path -LiteralPath $IdfPythonEnvPath).Path
. (Join-Path $IdfPath "export.ps1")
$IdfPython = Join-Path $env:IDF_PYTHON_ENV_PATH "Scripts/python.exe"
$IdfTool = Join-Path $IdfPath "tools/idf.py"
$version = (& $IdfPython $IdfTool --version | Out-String).Trim()
if ($LASTEXITCODE -ne 0 -or $version -ne "ESP-IDF v5.5.4") { throw "Requires ESP-IDF v5.5.4; detected: $version" }

# The same lock path also excludes the release shell workflows. Never remove a pre-existing lock.
$LockPath = "$BuildDir.owner.lock"
New-Item -ItemType Directory -Path (Split-Path -Parent $BuildDir) -Force | Out-Null
$LockStream = [IO.File]::Open($LockPath, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
try {
    $owner = [Text.Encoding]::UTF8.GetBytes(($plan | ConvertTo-Json -Depth 3))
    $LockStream.Write($owner, 0, $owner.Length)
    $LockStream.Flush()
    Push-Location $ProjectRoot
    try {
        & $IdfPython $IdfTool @IdfArgs reconfigure
        if ($LASTEXITCODE -ne 0) { throw "ESP-IDF configuration failed ($LASTEXITCODE)." }
        if (!(Test-Path -LiteralPath $ConfigPath)) { throw "ESP-IDF did not generate the selected sdkconfig." }
        Assert-ProfileConfig
        if (!$ConfigureOnly) {
            & $IdfPython $IdfTool @IdfArgs build
            if ($LASTEXITCODE -ne 0) { throw "ESP-IDF build failed ($LASTEXITCODE)." }
            Write-Host "Build only. Use the App image for OTA updates on the current layout."
            Write-Host "Both OTA slots are 8128 KiB. Use standard ESP-IDF ROM flashing for a single board or consult the maintainer workflow for batch provisioning."
        }
    } finally { Pop-Location }
} finally {
    $LockStream.Dispose()
    Remove-Item -LiteralPath $LockPath
}
