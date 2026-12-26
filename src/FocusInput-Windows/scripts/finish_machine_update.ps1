# Ask Windows for elevation only when the packaged-app TSF registration is stale.
[CmdletBinding()]
param([switch]$Preview, [switch]$AllowLegacy)

$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\legacy_retired.ps1"
Assert-XiaozhuLegacyRetired -AllowLegacy:$AllowLegacy
$clsid = '{7F3A1C42-9B5E-4D18-9A2F-6C8D1E4B7735}'
$keys = @(
    "HKLM:\SOFTWARE\Classes\CLSID\$clsid\InprocServer32",
    "HKCU:\SOFTWARE\Classes\CLSID\$clsid\InprocServer32"
)
$sourceDll = Join-Path (Split-Path -Parent $PSScriptRoot) 'build-core-release\bin\focus_tsf.dll'
$sourceShare = Join-Path (Split-Path -Parent $PSScriptRoot) 'build-core-release\bin\resources\share'
$names = @('focus_aosp.dict.yaml', 'focus_general.dict.yaml', 'focus_shared.dict.yaml', 'context-trigrams.tsv', 'word-model.bin')
if (-not (Test-Path -LiteralPath $sourceDll)) { throw "Missing tested DLL: $sourceDll" }

function Current-MachineDll {
    $managementStamp = Join-Path $env:ProgramFiles 'FocusInput\management-install.sha256'
    $managementSource = Join-Path (Split-Path -Parent $PSScriptRoot) 'build-core-release\bin\focus-quick-transfer.exe'
    $protectedManagement = Join-Path $env:ProgramFiles 'FocusInput\management\focus-quick-transfer.exe'
    if (-not (Test-Path -LiteralPath $protectedManagement) -or
        (Get-FileHash -LiteralPath $protectedManagement).Hash -ne (Get-FileHash -LiteralPath $managementSource).Hash) { return $null }
    if (-not (Test-Path -LiteralPath $managementStamp) -or
        [IO.File]::ReadAllText($managementStamp).Trim() -ne (Get-FileHash -LiteralPath $managementSource).Hash) { return $null }
    if (-not (Test-Path $keys[0]) -or -not (Test-Path $keys[1])) { return $null }
    $machine = (Get-Item -LiteralPath $keys[0]).GetValue('')
    $user = (Get-Item -LiteralPath $keys[1]).GetValue('')
    if (-not $machine -or $machine -ine $user -or -not (Test-Path -LiteralPath $machine)) {
        return $null
    }
    if ((Get-FileHash -Algorithm SHA256 $machine).Hash -ne
        (Get-FileHash -Algorithm SHA256 $sourceDll).Hash) { return $null }
    $legacyDll = Join-Path (Split-Path -Parent $machine) 'focus_tsf.dll'
    if (-not (Test-Path -LiteralPath $legacyDll) -or
        (Get-FileHash -Algorithm SHA256 $legacyDll).Hash -ne
        (Get-FileHash -Algorithm SHA256 $sourceDll).Hash) { return $null }
    $installedShare = Join-Path (Split-Path -Parent $machine) 'resources\share'
    foreach ($name in $names) {
        $sourceFile = Join-Path $sourceShare $name
        $installedFile = Join-Path $installedShare $name
        if (-not (Test-Path -LiteralPath $sourceFile) -or
            -not (Test-Path -LiteralPath $installedFile)) { return $null }
        if ((Get-FileHash -Algorithm SHA256 $sourceFile).Hash -ne
            (Get-FileHash -Algorithm SHA256 $installedFile).Hash) { return $null }
    }
    $matureSource = Join-Path $sourceShare 'mature'
    if (Test-Path -LiteralPath $matureSource) {
        foreach ($file in Get-ChildItem -LiteralPath $matureSource -File -Recurse) {
            $relative = $file.FullName.Substring($matureSource.Length + 1)
            $destination = Join-Path (Join-Path $installedShare 'mature') $relative
            if (-not (Test-Path -LiteralPath $destination) -or
                (Get-FileHash -LiteralPath $file.FullName).Hash -ne (Get-FileHash -LiteralPath $destination).Hash) { return $null }
        }
    }
    return $machine
}

$current = Current-MachineDll
if ($current) {
    Write-Host "Machine and user TSF DLLs match the tested build: $current"
    exit 0
}
if ($Preview) {
    Write-Host 'Machine TSF update is required; Windows will ask for administrator approval.'
    exit 0
}

$installer = Join-Path $PSScriptRoot 'install_tsf_machine_update.ps1'
$arguments = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$installer`"")
$result = Start-Process -FilePath 'powershell.exe' -Verb RunAs -ArgumentList $arguments `
    -PassThru -Wait -WindowStyle Hidden
if ($result.ExitCode -ne 0) { throw "Machine TSF update failed: exit code $($result.ExitCode)" }
if (-not (Current-MachineDll)) { throw 'Machine TSF registration does not match the tested build.' }
& powershell.exe -NoProfile -ExecutionPolicy Bypass -File `
    (Join-Path $PSScriptRoot 'reload_tsf.ps1')
if ($LASTEXITCODE -ne 0) { throw 'TSF shell refresh failed.' }
Write-Host 'Machine TSF update completed.'
