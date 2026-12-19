#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$LogDirectory,
    [Parameter(Mandatory)][datetime]$StartDate,
    [Parameter(Mandatory)][ValidateRange(0, [long]::MaxValue)][long]$StartOffset,
    [Parameter(Mandatory)][string]$HexPath,
    [ValidateRange(1, 3600)][int]$TimeoutSeconds = 90
)

$ErrorActionPreference = 'Stop'
$expectedHex = [IO.Path]::GetFullPath($HexPath)
$chip = 'STC32G144K246'
$stamp = '\[(\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2})\]'
$culture = [Globalization.CultureInfo]::InvariantCulture
$firstStamp = $StartDate.ToString('yyyy-MM-dd HH:mm:ss', $culture)
# AiCube v6.97C writes ANSI text (code page 936 on a Chinese Windows install).
$encoding = [Text.Encoding]::GetEncoding(0)

function Read-LogTail([string]$Path, [long]$Offset) {
    if (-not [IO.File]::Exists($Path)) { return }
    $share = [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete
    try {
        $stream = [IO.File]::Open($Path, 'Open', 'Read', $share)
        try {
            $null = $stream.Seek($Offset, [IO.SeekOrigin]::Begin)
            $reader = [IO.StreamReader]::new($stream, $encoding)
            try { $reader.ReadToEnd() } finally { $reader.Dispose() }
        } finally { $stream.Dispose() }
    } catch [IO.IOException] {
        # The next poll retries if the logger briefly holds the file exclusively.
    }
}

$timer = [Diagnostics.Stopwatch]::StartNew()
do {
    # Re-read only post-trigger bytes. A record may still be growing or span midnight.
    $record = $null
    for ($day = $StartDate.Date; $day -le [datetime]::Today; $day = $day.AddDays(1)) {
        $log = Join-Path $LogDirectory ($day.ToString('yyyyMMdd', $culture) + '.log')
        $offset = if ($day -eq $StartDate.Date) { $StartOffset } else { 0 }
        $tail = Read-LogTail $log $offset
        foreach ($line in ($tail -split '\r?\n')) {
            if ($line -match "^$stamp : Begin$") {
                $record = if ([string]::CompareOrdinal($Matches[1], $firstStamp) -ge 0) { @{} } else { $null }
            } elseif ($null -ne $record -and $line -match '^\*(MCUTYPE|FILENAME|ISPRESULT)\* : (.+)$') {
                $record[$Matches[1]] = $Matches[2].Trim()
            } elseif ($null -ne $record -and $line -match "^$stamp : End$") {
                if ($record.MCUTYPE -eq $chip -and $record.FILENAME -eq $expectedHex -and $record.ISPRESULT -match '^-?\d+$') {
                    if ($record.ISPRESULT -ne '0') {
                        throw "AiCube-ISP reported ISPRESULT=$($record.ISPRESULT) for $expectedHex. Check its download status in $log."
                    }
                    Write-Host "AiCube-ISP confirmed $chip programmed successfully (ISPRESULT=0): $expectedHex"
                    return
                }
                $record = $null
            }
        }
    }
    Start-Sleep -Milliseconds 300
} while ($timer.Elapsed.TotalSeconds -lt $TimeoutSeconds)
throw "No completed AiCube-ISP result for $expectedHex within $TimeoutSeconds seconds. Check the USB-Writer and download status in AiCube-ISP, and its logs under $LogDirectory."
