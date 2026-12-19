param([string]$Compiler = 'C:\msys64\ucrt64\bin\gcc.exe')

$ErrorActionPreference = 'Stop'
$workspace = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$firmware = Join-Path $workspace 'STC32G144K246_100Pin_Library\Example\Coreboard_Demo\E15_motor_pid\user'
$output = Join-Path $workspace '.build\motor-pid-logic'
New-Item -ItemType Directory -Force -Path $output | Out-Null
$binary = Join-Path $output 'test_motor_pid.exe'

& $Compiler '-std=c99' '-O2' '-Wall' '-Wextra' '-Werror' "-I$firmware" `
    (Join-Path $PSScriptRoot 'test_motor_pid.c') (Join-Path $firmware 'motor_pid.c') '-o' $binary
if ($LASTEXITCODE -ne 0) { throw "Host compiler failed: $LASTEXITCODE" }

& $binary
if ($LASTEXITCODE -ne 0) { throw "Motor PID host test failed: $LASTEXITCODE" }

$pwmTest = Join-Path $PSScriptRoot 'test_motor_pwm.c'
$binary = Join-Path $output 'test_motor_pwm.exe'
& $Compiler '-std=c99' '-O2' '-Wall' '-Wextra' '-Werror' `
    "-I$PSScriptRoot" "-I$firmware" $pwmTest '-o' $binary
if ($LASTEXITCODE -ne 0) { throw "Motor PWM host compiler failed: $LASTEXITCODE" }
& $binary
if ($LASTEXITCODE -ne 0) { throw "Motor PWM initialization test failed: $LASTEXITCODE" }

$controlTest = Join-Path $PSScriptRoot 'test_motor_control.c'
$pidSource = Join-Path $firmware 'motor_pid.c'
foreach ($mode in @('setup', 'zero-target', 'zero-left', 'configured', 'board')) {
    $binary = Join-Path $output "test_motor_control_$mode.exe"
    $defines = @()
    if ($mode -eq 'setup') { $defines = @('-DMOTOR_PID_TEST_SETUP') }
    if ($mode -eq 'zero-target') { $defines = @('-DMOTOR_PID_TEST_ZERO_TARGET') }
    if ($mode -eq 'zero-left') { $defines = @('-DMOTOR_PID_TEST_ZERO_LEFT') }
    if ($mode -eq 'configured') { $defines = @('-DMOTOR_PID_TEST_CONFIGURED') }
    & $Compiler '-std=c99' '-O2' '-Wall' '-Wextra' '-Werror' $defines `
        "-I$PSScriptRoot" "-I$firmware" $controlTest $pidSource '-o' $binary
    if ($LASTEXITCODE -ne 0) { throw "Motor control host compiler failed ($mode): $LASTEXITCODE" }

    & $binary
    if ($LASTEXITCODE -ne 0) { throw "Motor control host test failed ($mode): $LASTEXITCODE" }
}
