# Update the machine COM registration used by packaged Windows applications.
# Run elevated after build_tsf_staged.bat and the user-level tests succeed.
[CmdletBinding()]
param([switch]$DryRun, [switch]$AllowLegacy)

$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\legacy_retired.ps1"
Assert-XiaozhuLegacyRetired -AllowLegacy:$AllowLegacy
trap {
    $failurePath = Join-Path (Split-Path -Parent $PSScriptRoot) 'build-core-release\machine-update-error.txt'
    [IO.File]::WriteAllText($failurePath, $_.ToString() + [Environment]::NewLine + $_.ScriptStackTrace, [Text.UTF8Encoding]::new($false))
    exit 1
}
$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = [Security.Principal.WindowsPrincipal]::new($identity)
if (-not $DryRun -and -not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw 'Administrator approval is required to update the machine TSF registration.'
}

$clsid = '{7F3A1C42-9B5E-4D18-9A2F-6C8D1E4B7735}'
$source = Join-Path (Split-Path -Parent $PSScriptRoot) 'build-core-release\bin'
$target = Join-Path $env:ProgramFiles 'FocusInput'
$share = Join-Path $target 'resources\share'
$sourceDll = Join-Path $source 'focus_tsf.dll'
$dictionaries = @('focus_aosp.dict.yaml', 'focus_general.dict.yaml', 'focus_shared.dict.yaml', 'context-trigrams.tsv', 'word-model.bin')
$profile = "HKLM:\SOFTWARE\Microsoft\CTF\TIP\$clsid\LanguageProfile\0x00000804\{2B6D9E18-4F3C-4A92-BE71-05D83A9622C4}"
if (-not (Test-Path $profile)) {
    throw 'The machine TSF language profile is missing; use the full installer first.'
}
if (-not (Test-Path -LiteralPath $sourceDll)) { throw "Missing build output: $sourceDll" }
foreach ($name in $dictionaries) {
    $file = Join-Path (Join-Path $source 'resources\share') $name
    if (-not (Test-Path -LiteralPath $file)) { throw "Missing dictionary: $file" }
}
if ($DryRun) {
    Write-Host "Would copy the tested DLL and dictionaries into $target and update HKLM/HKCU COM paths."
    exit 0
}

New-Item -ItemType Directory -Path $share -Force | Out-Null
$version = (Get-Date -Format 'yyyyMMddHHmmss') + '.' + [guid]::NewGuid().ToString('N').Substring(0, 8)
$installedDll = Join-Path $target "focus_tsf.$version.dll"
Copy-Item -LiteralPath $sourceDll -Destination $installedDll -ErrorAction Stop
if ((Get-FileHash -Algorithm SHA256 $sourceDll).Hash -ne
    (Get-FileHash -Algorithm SHA256 $installedDll).Hash) {
    throw 'Installed DLL hash differs from the tested build.'
}
$legacyDll = Join-Path $target 'focus_tsf.dll'
if (Test-Path -LiteralPath $legacyDll) {
    if ((Get-FileHash -Algorithm SHA256 $legacyDll).Hash -ne
        (Get-FileHash -Algorithm SHA256 $sourceDll).Hash) {
        $staleDll = Join-Path $target "focus_tsf.stale.$version.dll"
        Move-Item -LiteralPath $legacyDll -Destination $staleDll -ErrorAction Stop
        try {
            Copy-Item -LiteralPath $sourceDll -Destination $legacyDll -ErrorAction Stop
        }
        catch {
            Move-Item -LiteralPath $staleDll -Destination $legacyDll -ErrorAction SilentlyContinue
            throw
        }
    }
} else {
    Copy-Item -LiteralPath $sourceDll -Destination $legacyDll -ErrorAction Stop
}
if ((Get-FileHash -Algorithm SHA256 $legacyDll).Hash -ne
    (Get-FileHash -Algorithm SHA256 $sourceDll).Hash) {
    throw 'Legacy DLL hash differs from the tested build.'
}
foreach ($name in $dictionaries) {
    $sourceFile = Join-Path (Join-Path $source 'resources\share') $name
    $installedFile = Join-Path $share $name
    Copy-Item -LiteralPath $sourceFile -Destination $installedFile -Force -ErrorAction Stop
    if ((Get-FileHash -Algorithm SHA256 $sourceFile).Hash -ne
        (Get-FileHash -Algorithm SHA256 $installedFile).Hash) {
        throw "Installed dictionary hash differs from the tested build: $name"
    }
}

$matureSource = Join-Path $source 'resources\share\mature'
if (Test-Path -LiteralPath $matureSource) {
    foreach ($file in Get-ChildItem -LiteralPath $matureSource -File -Recurse) {
        $relative = $file.FullName.Substring($matureSource.Length + 1)
        $destination = Join-Path (Join-Path $share 'mature') $relative
        New-Item -ItemType Directory -Path (Split-Path -Parent $destination) -Force | Out-Null
        if (-not (Test-Path -LiteralPath $destination) -or
            (Get-FileHash -LiteralPath $file.FullName).Hash -ne (Get-FileHash -LiteralPath $destination).Hash) {
            Copy-Item -LiteralPath $file.FullName -Destination $destination -Force
        }
        if ((Get-FileHash -LiteralPath $file.FullName).Hash -ne (Get-FileHash -LiteralPath $destination).Hash) {
            throw "Mature runtime hash mismatch: $relative"
        }
    }
}

$keys = @(
    "HKLM:\SOFTWARE\Classes\CLSID\$clsid\InprocServer32",
    "HKCU:\SOFTWARE\Classes\CLSID\$clsid\InprocServer32"
)
$previous = @{}
foreach ($key in $keys) {
    if (-not (Test-Path $key)) { throw "Missing COM registration: $key" }
    $previous[$key] = (Get-Item -LiteralPath $key).GetValue('')
}
try {
    foreach ($key in $keys) { Set-Item -LiteralPath $key -Value $installedDll }
    foreach ($key in $keys) {
        if ((Get-Item -LiteralPath $key).GetValue('') -ine $installedDll) {
            throw "COM registration did not persist: $key"
        }
    }
}
catch {
    foreach ($key in $keys) {
        if ($null -ne $previous[$key]) { Set-Item -LiteralPath $key -Value $previous[$key] }
    }
    throw
}
$managementTarget = Join-Path $target 'management'
$managementSource = Join-Path $source 'focus-quick-transfer.exe'
if (Test-Path -LiteralPath $managementSource) {
    New-Item -ItemType Directory -Path $managementTarget -Force | Out-Null
    $runtimeSource = Join-Path $source 'transfer-runtime'
    $runtimeTarget = Join-Path $managementTarget 'transfer-runtime'
    foreach ($runtimeFile in Get-ChildItem -LiteralPath $runtimeSource -File -Recurse) {
        $relative = $runtimeFile.FullName.Substring($runtimeSource.Length + 1)
        $destination = Join-Path $runtimeTarget $relative
        if ((Test-Path -LiteralPath $destination) -and
            (Get-FileHash -LiteralPath $destination).Hash -eq (Get-FileHash -LiteralPath $runtimeFile.FullName).Hash) { continue }
        New-Item -ItemType Directory -Path (Split-Path -Parent $destination) -Force | Out-Null
        Copy-Item -LiteralPath $runtimeFile.FullName -Destination $destination -Force -ErrorAction Stop
    }
    $managementExe = Join-Path $managementTarget 'focus-quick-transfer.exe'
    if (-not (Test-Path -LiteralPath $managementExe) -or
        (Get-FileHash -LiteralPath $managementExe).Hash -ne (Get-FileHash -LiteralPath $managementSource).Hash) {
        Copy-Item -LiteralPath $managementSource -Destination $managementExe -Force -ErrorAction Stop
    }
    if ((Get-FileHash -LiteralPath $managementSource).Hash -ne (Get-FileHash -LiteralPath (Join-Path $managementTarget 'focus-quick-transfer.exe')).Hash) {
        throw 'Management component hash mismatch in the system-visible user directory.'
    }
    Write-Host 'Management component installed in the system-visible user directory.'
    $runKey = 'HKCU:\SOFTWARE\Microsoft\Windows\CurrentVersion\Run'
    New-ItemProperty -Path $runKey -Name 'FocusInputQuickTransfer' -Value ('"' + $managementExe + '" --service') -PropertyType String -Force | Out-Null
    [IO.File]::WriteAllText((Join-Path $target 'management-install.sha256'), (Get-FileHash -LiteralPath $managementSource).Hash, [Text.UTF8Encoding]::new($false))
}
Write-Host "Machine and user COM registration now point to: $installedDll"
