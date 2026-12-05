param([string]$Compiler = '')

$ErrorActionPreference = 'Stop'
if (-not $Compiler) {
    $cmd = Get-Command gcc.exe -ErrorAction SilentlyContinue
    if ($cmd) { $Compiler = $cmd.Source } else { $Compiler = 'C:\msys64\ucrt64\bin\gcc.exe' }
}

$workspace = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
Push-Location $workspace
try {
    $output = '.build\project-tests'
    New-Item -ItemType Directory -Force -Path $output | Out-Null
    $binary = Join-Path $output 'test_bsp.exe'

    & $Compiler '-std=c99' '-O2' '-Wall' '-Wextra' '-Werror' '-DBSP_HOST_TEST' `
        '-Iproject\tests' '-Iproject\bsp' '-Iproject\app' `
        'project\tests\test_bsp.c' `
        'project\bsp\bsp_motor.c' 'project\bsp\bsp_encoder.c' 'project\bsp\bsp_uart_dma.c' 'project\app\uart_cmd.c' `
        '-o' $binary
    if ($LASTEXITCODE -ne 0) { throw "BSP host compiler failed: $LASTEXITCODE" }

    & (Join-Path '.' $binary)
    if ($LASTEXITCODE -ne 0) { throw "BSP host test failed: $LASTEXITCODE" }

    & $Compiler '-std=c99' '-O2' '-Wall' '-Wextra' '-Werror' '-Wno-main' '-fsyntax-only' '-DBSP_HOST_TEST' `
        '-Iproject\tests' '-Iproject\bsp' '-Iproject\app' 'project\app\main.c'
    if ($LASTEXITCODE -ne 0) { throw "project/app/main.c syntax check failed: $LASTEXITCODE" }
    Write-Output "PASS: project/app/main.c strict syntax & warning check clean."
}
finally {
    Pop-Location
}
