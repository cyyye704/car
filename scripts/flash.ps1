#requires -Version 5.1
[CmdletBinding()]
param(
    [switch]$Prepare,
    [string]$Uv4Path = 'C:\Keil\UV4\UV4.exe',
    [ValidateRange(1, 3600)][int]$TimeoutSeconds = 90
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$directory = Join-Path $root '.build\flash'
$watchedHex = Join-Path $directory 'MOTOR_PID.hex'
$null = New-Item -ItemType Directory -Path $directory -Force

try {
    $lock = [IO.File]::Open((Join-Path $directory 'flash.lock'), 'OpenOrCreate', 'ReadWrite', 'None')
} catch [IO.IOException] {
    throw '另一个烧录命令正在运行，请等它结束后再试。'
}

$pending = Join-Path $directory 'MOTOR_PID.pending'
try {
    $firstUse = -not [IO.File]::Exists($watchedHex)
    if ($firstUse -or -not $Prepare) {
        $firmware = & "$PSScriptRoot\build-motor.ps1" -ClosedLoop -ForFlash -Uv4Path $Uv4Path
        if ($LASTEXITCODE -ne 0 -or -not $firmware.Path) { throw 'E15 编译或 HEX 校验失败，烧录已停止。' }
        [IO.File]::Copy($firmware.Path, $pending, $true)
        if ((Get-FileHash -LiteralPath $pending -Algorithm SHA256).Hash -ne $firmware.Sha256) {
            throw '待烧录文件与本次校验通过的 HEX 不一致。'
        }
        if ($firstUse) { [IO.File]::Move($pending, $watchedHex) }
    }

    if ($firstUse -or $Prepare) {
        Write-Host "在 AiCube-ISP 中选择 STC32G144K246，打开程序文件：`n$watchedHex"
        Write-Host '勾选「当目标文件变化时自动装载并发送下载命令」，保持 AiCube-ISP 打开。'
        if ($Prepare) { return }
        $null = Read-Host '首次配置完成后按回车继续'
        [IO.File]::Copy($firmware.Path, $pending, $true)
    }

    $isp = @(Get-Process -Name 'AiCube-ISP*' -ErrorAction SilentlyContinue)
    if ($isp.Count -ne 1) { throw '请打开一个 AiCube-ISP 窗口并载入 .build\flash\MOTOR_PID.hex，然后重试。' }
    $logDirectory = Join-Path (Split-Path -Parent $isp[0].Path) 'stcisp_log'
    Write-Host '请将驱动开关拨到 OFF、断开电机 12 V，仅保留核心板 USB 供电。'
    & "$PSScriptRoot\enter-usb-isp.ps1"

    # AiCube watches the modification time. Replace the complete file even when
    # rebuilding identical code, and only after the USB writer is present.
    [IO.File]::SetLastWriteTimeUtc($pending, [datetime]::UtcNow)
    $start = Get-Date
    $log = Join-Path $logDirectory ($start.ToString('yyyyMMdd') + '.log')
    $offset = if ([IO.File]::Exists($log)) { (Get-Item -LiteralPath $log).Length } else { 0 }
    [IO.File]::Replace($pending, $watchedHex, [NullString]::Value)
    Write-Host "已交给 AiCube-ISP，等待本次烧录结果。SHA256 $($firmware.Sha256)"
    & "$PSScriptRoot\wait-isp-result.ps1" -LogDirectory $logDirectory -StartDate $start `
        -StartOffset $offset -HexPath $watchedHex -TimeoutSeconds $TimeoutSeconds
} finally {
    try { [IO.File]::Delete($pending) } finally { $lock.Dispose() }
}
