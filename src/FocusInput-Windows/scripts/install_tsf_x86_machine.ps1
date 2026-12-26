param([switch]$AllowLegacy)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\legacy_retired.ps1"
Assert-XiaozhuLegacyRetired -AllowLegacy:$AllowLegacy
$source = Join-Path (Split-Path -Parent $PSScriptRoot) 'build-core-x86\bin'
$hash = (Get-FileHash (Join-Path $source 'focus_tsf.dll')).Hash.Substring(0,16).ToLowerInvariant()
$target = Join-Path $env:ProgramW6432 "FocusInput\x86\$hash"
New-Item -ItemType Directory -Path $target -Force | Out-Null
foreach ($name in @('focus_tsf.dll','focus-register.exe','focus.ico')) {
    Copy-Item -LiteralPath (Join-Path $source $name) -Destination $target -Force
}
Copy-Item -LiteralPath (Join-Path $source 'resources') -Destination $target -Recurse -Force
$path = "SOFTWARE\Classes\CLSID\{7F3A1C42-9B5E-4D18-9A2F-6C8D1E4B7735}\InprocServer32"
foreach ($hive in @([Microsoft.Win32.RegistryHive]::LocalMachine,[Microsoft.Win32.RegistryHive]::CurrentUser)) {
    $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey($hive,[Microsoft.Win32.RegistryView]::Registry32)
    $key = $base.CreateSubKey($path)
    try {
        $key.SetValue('',(Join-Path $target 'focus_tsf.dll'))
        $key.SetValue('ThreadingModel','Apartment')
    } finally { $key.Dispose(); $base.Dispose() }
}
& (Join-Path $target 'focus-register.exe') probe-com
if ($LASTEXITCODE -ne 0) { throw 'x86 COM probe failed' }
