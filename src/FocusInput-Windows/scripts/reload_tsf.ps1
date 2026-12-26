# Refresh the shell after a per-user TSF update. Host applications keep their
# loaded DLL until they exit, so compare module paths rather than timestamps.
[CmdletBinding()]
param([switch]$NoExplorer, [switch]$AllowLegacy)

$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\legacy_retired.ps1"
Assert-XiaozhuLegacyRetired -AllowLegacy:$AllowLegacy
$clsid = '{7F3A1C42-9B5E-4D18-9A2F-6C8D1E4B7735}'
$dll = $null
foreach ($hive in @('HKCU:', 'HKLM:')) {
    $key = "$hive\SOFTWARE\Classes\CLSID\$clsid\InprocServer32"
    if (Test-Path $key) {
        $value = (Get-ItemProperty $key).'(default)'
        if ($value) { $dll = $value; break }
    }
}
if (-not $dll -or -not (Test-Path -LiteralPath $dll)) {
    throw "Registered FocusInput DLL is missing: $dll"
}
$dll = (Get-Item -LiteralPath $dll).FullName
Write-Host "Registered DLL: $dll"

# A changed COM path alone does not prove what TSF will load in a new host.
$probe = Join-Path (Split-Path -Parent $PSScriptRoot) `
    'build-core-release\bin\focus_tsf_host_test.exe'
if (-not (Test-Path -LiteralPath $probe)) { throw "Missing TSF load probe: $probe" }
& $probe --probe-dll
if ($LASTEXITCODE -ne 0) {
    # The old CTF monitor can retain the previous registration for this logon
    # session. Restart only the current session's monitor and verify again.
    $sessionId = (Get-Process -Id $PID).SessionId
    $monitors = @(Get-Process ctfmon -ErrorAction SilentlyContinue |
        Where-Object { $_.SessionId -eq $sessionId })
    try {
        foreach ($monitor in $monitors) { Stop-Process -Id $monitor.Id -Force }
    }
    catch {
        throw 'TSF still loads an old DLL and CTF monitor could not be stopped. Sign out of Windows and sign back in before testing the new build.'
    }
    Start-Sleep -Milliseconds 400
    $running = @(Get-Process ctfmon -ErrorAction SilentlyContinue |
        Where-Object { $_.SessionId -eq $sessionId })
    if ($running.Count -eq 0) {
        Start-Process -FilePath (Join-Path $env:WINDIR 'System32\ctfmon.exe') `
            -WindowStyle Hidden
    }
    Start-Sleep -Milliseconds 400
    $running = @(Get-Process ctfmon -ErrorAction SilentlyContinue |
        Where-Object { $_.SessionId -eq $sessionId })
    if ($running.Count -eq 0) { throw 'CTF monitor did not restart.' }
    Write-Host "CTF monitor refreshed for session $sessionId."
    & $probe --probe-dll
    if ($LASTEXITCODE -ne 0) {
        throw 'A new TSF host still loads an old DLL. Sign out of Windows and sign back in before testing the new build.'
    }
}

$holders = @()
foreach ($line in (& tasklist /m focus_tsf* /fo csv /nh 2>$null)) {
    if ($line -notmatch '^"(?<name>[^"]+)","(?<pid>\d+)",') { continue }
    $procId = [int]$Matches['pid']
    try {
        $process = Get-Process -Id $procId -ErrorAction Stop
        $modules = @($process.Modules | Where-Object { $_.ModuleName -like 'focus_tsf*' })
        foreach ($module in $modules) {
            $holders += [pscustomobject]@{
                Name = $process.ProcessName
                Id = $procId
                LoadedDll = $module.FileName
                Stale = $module.FileName -ine $dll
            }
        }
    }
    catch {
        Write-Warning "Cannot inspect FocusInput module in PID $procId"
    }
}

$stale = @($holders | Where-Object { $_.Stale })
if ($stale.Count -eq 0) {
    Write-Host 'No inspected process is using an older FocusInput DLL.'
    exit 0
}
Write-Host "Processes using an older DLL: $($stale.Count)"
$stale | Sort-Object Name, Id -Unique | Format-Table Name, Id, LoadedDll -AutoSize

$explorers = @($stale | Where-Object { $_.Name -ieq 'explorer' })
if ($NoExplorer) {
    Write-Host 'Explorer restart skipped (-NoExplorer).'
}
elseif ($explorers.Count -gt 0) {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = [Security.Principal.WindowsPrincipal]::new($identity)
    if ($principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        throw 'Run as a normal user; restarting Explorer from an elevated process is unsafe.'
    }
    Write-Host 'Restarting Explorer to unload its older TSF DLL...'
    foreach ($item in ($explorers | Sort-Object Id -Unique)) {
        Stop-Process -Id $item.Id -Force
    }
    Start-Sleep -Milliseconds 1200
    if (-not (Get-Process explorer -ErrorAction SilentlyContinue)) {
        Start-Process explorer.exe
    }
    Write-Host 'Explorer restarted.'
}

$other = @($stale | Where-Object { $_.Name -ine 'explorer' })
if ($other.Count -gt 0) {
    Write-Host 'Close and reopen these applications after saving their work:'
    $other | Sort-Object Name -Unique | ForEach-Object { Write-Host "  $($_.Name)" }
}
