#requires -Version 5.1
[CmdletBinding()]
param(
    [ValidateRange(1, 600)][int]$TimeoutSeconds = 60
)

$ErrorActionPreference = 'Stop'

function Get-StcBoard {
    # Only USB device nodes count. The HID child of a Writer is the same board.
    Get-CimInstance -ClassName Win32_PnPEntity -Property DeviceID, Name -Filter "Present = TRUE AND DeviceID LIKE 'USB%VID_34BF&PID_%'" |
        Where-Object { $_.DeviceID -match '^USB\\VID_34BF&PID_(1001|FF02)\\' }
}

function Send-IspCommand([string]$PortName) {
    $port = New-Object System.IO.Ports.SerialPort -ArgumentList $PortName, 115200
    try {
        $port.WriteTimeout = 1000
        $port.Open()
        $port.Write('@STCISP#')
    }
    finally {
        $port.Dispose()
    }
}

$timer = [Diagnostics.Stopwatch]::StartNew()
$attemptedReset = $false
Write-Host 'Waiting for one STC USB Writer. Keep the motor driver OFF and the motor 12 V supply disconnected.'
Write-Host 'For older firmware or a busy COM port, hold P32, tap RST, then release P32. If needed, hold P32 while reconnecting USB power.'

do {
    $boards = @(Get-StcBoard)
    if ($boards.Count -gt 1) {
        throw 'Multiple STC boards detected. Connect only the board to be programmed and run the command again.'
    }
    if ($boards.Count -eq 1) {
        if ($boards[0].DeviceID -match '^USB\\VID_34BF&PID_1001\\') {
            Write-Host 'STC USB Writer detected.'
            return
        }
        if (-not $attemptedReset -and $boards[0].Name -match '\((COM\d+)\)') {
            $portName = $Matches[1]
            $attemptedReset = $true
            try {
                Send-IspCommand $portName
                Write-Host "Requested USB ISP via $portName. Waiting for the USB Writer."
            }
            catch {
                Write-Warning "Could not request USB ISP via $portName. Use P32 and reset or USB power. $($_.Exception.Message)"
            }
        }
    }
    Start-Sleep -Milliseconds 400
} while ($timer.Elapsed.TotalSeconds -lt $TimeoutSeconds)

throw "Timed out waiting for STC USB Writer (34BF:1001) after $TimeoutSeconds seconds. Check the USB data cable and repeat the P32 power-on sequence."
