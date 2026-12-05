#requires -Version 5.1
param(
    [Alias('b')][switch]$Incremental,
    [string]$Uv4Path = 'C:\Keil\UV4\UV4.exe'
)

$ErrorActionPreference = 'Stop'
if (-not (Test-Path -LiteralPath $Uv4Path -PathType Leaf)) {
    throw "Keil UV4.exe not found at '$Uv4Path'. Pass -Uv4Path <path>."
}

$proj = Join-Path $PSScriptRoot 'mdk\car_bsp.uvproj'
$hex  = Join-Path $PSScriptRoot 'mdk\out_file\CAR_BSP.hex'
$logDir = Join-Path (Split-Path -Parent $PSScriptRoot) '.build\car-bsp'
New-Item -ItemType Directory -Force -Path $logDir | Out-Null
$log = Join-Path $logDir 'keil.log'
if (Test-Path -LiteralPath $log) { Remove-Item -Force -LiteralPath $log }

$mode = if ($Incremental) { '-b' } else { '-r' }
$proc = Start-Process -FilePath $Uv4Path -ArgumentList @($mode, $proj, '-j0', '-t', 'stc32g144k246', '-o', $log) -Wait -PassThru
if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log }
if ($proc.ExitCode -gt 1) { throw "Keil build failed with exit code $($proc.ExitCode)." }
if (-not (Test-Path -LiteralPath $hex -PathType Leaf)) { throw "Expected HEX not found: $hex" }
Write-Host "SUCCESS: $hex"
