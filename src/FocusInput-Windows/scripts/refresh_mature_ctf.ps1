[CmdletBinding()]
param([switch]$Elevated, [int]$TargetSession = -1, [int]$PreviousWorker = 0)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$result = Join-Path $root 'build-mature-adapter\ctf-refresh-result.json'
if ($TargetSession -lt 0) { $TargetSession = (Get-Process -Id $PID).SessionId }
if (-not $Elevated) {
    $arguments = '-NoProfile -NonInteractive -ExecutionPolicy Bypass -File "' + $PSCommandPath + '" -Elevated -TargetSession ' + $TargetSession + ' -PreviousWorker ' + $PreviousWorker
    $child = Start-Process powershell.exe -ArgumentList $arguments -Verb RunAs -WindowStyle Hidden -PassThru
    $child.WaitForExit()
    if ($child.ExitCode -ne 0) { throw "CTF refresh failed: $($child.ExitCode); see $result" }
    [Console]::WriteLine([IO.File]::ReadAllText($result, [Text.Encoding]::UTF8))
    exit 0
}
try {
    if ((Get-Process -Id $PID).SessionId -ne $TargetSession) { throw 'Session mismatch' }
    if ($PreviousWorker -gt 0) {
        $previous = Get-CimInstance Win32_Process -Filter "ProcessId=$PreviousWorker"
        if ($previous -and $previous.Name -eq 'powershell.exe' -and $previous.CommandLine -like '*refresh_mature_ctf.ps1*') {
            Stop-Process -Id $PreviousWorker -Force -ErrorAction Stop
        }
    }
    $before = @(Get-Process ctfmon -ErrorAction SilentlyContinue | Where-Object { $_.SessionId -eq $TargetSession })
    foreach ($monitor in $before) { Stop-Process -Id $monitor.Id -Force -ErrorAction Stop }
    Start-Sleep -Milliseconds 500
    $after = @(Get-Process ctfmon -ErrorAction SilentlyContinue | Where-Object { $_.SessionId -eq $TargetSession })
    if ($after.Count -eq 0) {
        Start-Process -FilePath (Join-Path $env:WINDIR 'System32\ctfmon.exe') -WindowStyle Hidden
        Start-Sleep -Milliseconds 500
        $after = @(Get-Process ctfmon -ErrorAction SilentlyContinue | Where-Object { $_.SessionId -eq $TargetSession })
    }
    if ($after.Count -eq 0) { throw 'CTF monitor did not start' }
    $data = @{ success=$true; session=$TargetSession; before=@($before.Id); after=@($after.Id); utc=[DateTime]::UtcNow.ToString('o') }
    [IO.File]::WriteAllText($result, ($data | ConvertTo-Json -Depth 4), [Text.UTF8Encoding]::new($false))
} catch {
    [IO.File]::WriteAllText($result, (@{success=$false; error=$_.ToString()} | ConvertTo-Json), [Text.UTF8Encoding]::new($false))
    exit 1
}
