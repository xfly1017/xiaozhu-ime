# Install the VS2022 ATL component required for building Weasel.
# Must be run from an elevated (Administrator) PowerShell.
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File D:\XiaozhuIME\src\XiaozhuIME\tools\install-atl-admin.ps1

$ErrorActionPreference = 'Stop'
$vsPath = 'D:\dev\VS2022'
$component = 'Microsoft.VisualStudio.Component.VC.ATL'
$installer = 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vs_installer.exe'

$principal = [Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Error 'This script must be run from an elevated PowerShell (Run as Administrator).'
    exit 1
}
if (-not (Test-Path -LiteralPath $installer)) {
    Write-Error "Visual Studio Installer not found: $installer"
    exit 1
}

Write-Host "Installing $component into $vsPath"
$installArgs = @(
    'modify',
    '--installPath', $vsPath,
    '--add', $component,
    '--passive',
    '--norestart'
)
# The current PowerShell is already elevated: call the installer directly.
# Adding -Verb RunAs here would trigger a second UAC prompt and may fail.
Write-Host 'Calling Visual Studio Installer from the elevated process...'
& $installer @installArgs
$code = $LASTEXITCODE
Write-Host "VS Installer exit code: $code"
if ($code -ne 0 -and $code -ne 3010) {
    Write-Warning "Installer returned $code (3010 = success, reboot required). Check VS Installer logs."
}

# Verify: atlmfc should appear under the VS2022 MSVC toolset directory.
$toolset = Get-ChildItem -LiteralPath "$vsPath\VC\Tools\MSVC" -Directory |
    Sort-Object Name -Descending | Select-Object -First 1
if (-not $toolset) {
    Write-Error "No MSVC toolset found under $vsPath\VC\Tools\MSVC"
    exit 2
}
$atl = Join-Path $toolset.FullName 'atlmfc\include\atlbase.h'
if (Test-Path -LiteralPath $atl) {
    Write-Host "ATL ready: $atl"
    exit 0
}
Write-Error "ATL still missing. Expected: $atl (a reboot may be required; rerun this script afterwards)."
exit 2
