[CmdletBinding()]
param([switch]$Machine, [switch]$Rollback, [switch]$AllowLegacy)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\legacy_retired.ps1"
Assert-XiaozhuLegacyRetired -AllowLegacy:$AllowLegacy
$root = Split-Path -Parent $PSScriptRoot
$state = Join-Path $root 'build-mature-adapter\production-install-state.json'
if (-not $Machine) {
    $arguments = '-NoProfile -ExecutionPolicy Bypass -File "' + $PSCommandPath + '" -Machine'
    if ($Rollback) { $arguments += ' -Rollback' }
    $process = Start-Process powershell.exe -ArgumentList $arguments -Verb RunAs -WindowStyle Hidden -Wait -PassThru
    if ($process.ExitCode -ne 0) { throw "Machine installation failed: $($process.ExitCode)" }
    exit 0
}
trap {
    [IO.File]::WriteAllText((Join-Path $root 'build-mature-adapter\production-install-error.txt'), $_.ToString(), [Text.UTF8Encoding]::new($false))
    exit 1
}
$principal = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Administrator required' }
$path = 'SOFTWARE\Classes\CLSID\{7F3A1C42-9B5E-4D18-9A2F-6C8D1E4B7735}\InprocServer32'
$entries = @()
foreach ($arch in @('x64', 'x86')) {
    $view = if ($arch -eq 'x64') { [Microsoft.Win32.RegistryView]::Registry64 } else { [Microsoft.Win32.RegistryView]::Registry32 }
    foreach ($hive in @('LocalMachine', 'CurrentUser')) {
        $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey([Microsoft.Win32.RegistryHive]::$hive, $view)
        $key = $base.OpenSubKey($path)
        if (-not $key) { throw "Missing existing registration: $arch $hive" }
        try { $entries += [pscustomobject]@{ arch=$arch; hive=$hive; previous=$key.GetValue('') } }
        finally { $key.Dispose(); $base.Dispose() }
    }
}
if ($Rollback) {
    $saved = Get-Content -LiteralPath $state -Raw -Encoding UTF8 | ConvertFrom-Json
    $entries = $saved.entries
} else {
    $targets = @{}
    foreach ($arch in @('x64', 'x86')) {
        $build = if ($arch -eq 'x64') { 'build-mature-production' } else { 'build-mature-production-x86' }
        $source = Join-Path $root ($build + '\bin')
        $hash = (Get-FileHash -LiteralPath (Join-Path $source 'focus_tsf.dll')).Hash.Substring(0,16).ToLowerInvariant()
        $target = Join-Path $env:ProgramFiles ('FocusInput\mature\' + $arch + '\' + $hash)
        foreach ($file in Get-ChildItem -LiteralPath $source -File -Recurse) {
            $relative = $file.FullName.Substring($source.Length + 1)
            $destination = Join-Path $target $relative
            New-Item -ItemType Directory -Path (Split-Path -Parent $destination) -Force | Out-Null
            Copy-Item -LiteralPath $file.FullName -Destination $destination -Force
            if ((Get-FileHash -LiteralPath $file.FullName).Hash -ne (Get-FileHash -LiteralPath $destination).Hash) { throw "Hash mismatch: $relative" }
        }
        if (-not (Test-Path -LiteralPath (Join-Path $target 'resources\share\mature\runtime\libmature_session_bridge.dll'))) { throw "Missing runtime: $arch" }
        $targets[$arch] = Join-Path $target 'focus_tsf.dll'
    }
    [IO.File]::WriteAllText($state, (@{ entries=$entries; targets=$targets } | ConvertTo-Json -Depth 5), [Text.UTF8Encoding]::new($false))
}
try {
    $compatibilitySource = if ($Rollback) {
        ($entries | Where-Object { $_.arch -eq 'x64' -and $_.hive -eq 'LocalMachine' }).previous
    } else { $targets['x64'] }
    & (Join-Path $PSScriptRoot 'sync_legacy_tsf_endpoint.ps1') -SourceDll $compatibilitySource
    foreach ($entry in $entries) {
        $view = if ($entry.arch -eq 'x64') { [Microsoft.Win32.RegistryView]::Registry64 } else { [Microsoft.Win32.RegistryView]::Registry32 }
        $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey([Microsoft.Win32.RegistryHive]::$($entry.hive), $view)
        $key = $base.OpenSubKey($path, $true)
        try {
            $value = if ($Rollback) { $entry.previous } else { $targets[$entry.arch] }
            $key.SetValue('', $value)
        } finally { $key.Dispose(); $base.Dispose() }
    }
} catch {
    foreach ($entry in $entries) {
        $view = if ($entry.arch -eq 'x64') { [Microsoft.Win32.RegistryView]::Registry64 } else { [Microsoft.Win32.RegistryView]::Registry32 }
        $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey([Microsoft.Win32.RegistryHive]::$($entry.hive), $view)
        $key = $base.OpenSubKey($path, $true)
        try { $key.SetValue('', $entry.previous) } finally { $key.Dispose(); $base.Dispose() }
    }
    throw
}
& (Join-Path $PSScriptRoot 'refresh_mature_ctf.ps1') -Elevated -TargetSession (Get-Process -Id $PID).SessionId
$refresh = [IO.File]::ReadAllText((Join-Path $root 'build-mature-adapter\ctf-refresh-result.json'), [Text.Encoding]::UTF8) | ConvertFrom-Json
if (-not $refresh.success) { throw 'COM updated but session cache refresh failed; inspect ctf-refresh-result.json' }
$oldError = Join-Path $root 'build-mature-adapter\production-install-error.txt'
if (Test-Path -LiteralPath $oldError) { Remove-Item -LiteralPath $oldError -Force }
[Console]::WriteLine('COM and current-session cache updated. Save and reopen existing applications to load the new IME.')
