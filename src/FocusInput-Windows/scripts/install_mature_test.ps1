[CmdletBinding()]
param([switch]$Machine, [switch]$Remove)
$ErrorActionPreference = 'Stop'
$package = Split-Path -Parent $PSScriptRoot
trap {
    [IO.File]::WriteAllText((Join-Path $package 'installer-error.log'), $_.ToString(), [Text.UTF8Encoding]::new($false))
    Write-Error $_ -ErrorAction Continue
    exit 1
}
$payload = Join-Path $package 'payload'
$manifest = Get-Content -LiteralPath (Join-Path $package 'manifest.json') -Raw -Encoding UTF8 | ConvertFrom-Json
$target = Join-Path $env:ProgramFiles ('FocusInput-MatureTest\' + $manifest.version)
$register = Join-Path $target 'focus-register.exe'

function Invoke-Checked([string]$exe, [string[]]$arguments) {
    & $exe @arguments
    if ($LASTEXITCODE -ne 0) { throw "Failed: $exe $arguments (exit $LASTEXITCODE)" }
}

if ($Machine) {
    $principal = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
    if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        throw 'Administrator approval is required for the separate TSF profile.'
    }
    if ($Remove) {
        Invoke-Checked $register @('uninstall')
        exit 0
    }
    foreach ($entry in $manifest.files) {
        $source = Join-Path $payload $entry.path
        if ((Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash -ne $entry.sha256) {
            throw "Package verification failed: $($entry.path)"
        }
    }
    New-Item -ItemType Directory -Path $target -Force | Out-Null
    foreach ($entry in $manifest.files) {
        $destination = Join-Path $target $entry.path
        $same = (Test-Path -LiteralPath $destination) -and
            ((Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash -eq $entry.sha256)
        if (-not $same) {
            New-Item -ItemType Directory -Path (Split-Path -Parent $destination) -Force | Out-Null
            Copy-Item -LiteralPath (Join-Path $payload $entry.path) -Destination $destination -Force
        }
        if ((Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash -ne $entry.sha256) {
            throw "Installed file verification failed: $($entry.path)"
        }
    }
    Invoke-Checked $register @('install')
    exit 0
}

function Invoke-Machine([bool]$removeProfile) {
    $arguments = '-NoProfile -ExecutionPolicy Bypass -File "' + $PSCommandPath + '" -Machine'
    if ($removeProfile) { $arguments += ' -Remove' }
    $process = Start-Process -FilePath 'powershell.exe' -ArgumentList $arguments -Verb RunAs -WindowStyle Hidden -Wait -PassThru
    if ($process.ExitCode -ne 0) { throw "Machine registration failed (exit $($process.ExitCode))." }
}

if ($Remove) {
    Invoke-Checked $register @('remove-user')
    Invoke-Machine $true
    Write-Host 'Test profile removed. Existing production profile and learning files are retained.'
    exit 0
}
Invoke-Machine $false
try {
    Invoke-Checked $register @('enable-user')
    Invoke-Checked $register @('probe-com')
    $testUser = Join-Path $package ('host-test-' + [guid]::NewGuid().ToString('N'))
    $env:FOCUS_TSF_TEST_USER_DIR = $testUser
    $hostLog = Join-Path $package 'host-test.log'
    $output = & (Join-Path $target 'focus_tsf_host_test.exe') 2>&1
    $hostExit = $LASTEXITCODE
    [IO.File]::WriteAllLines($hostLog, [string[]]$output, [Text.UTF8Encoding]::new($false))
    Remove-Item Env:\FOCUS_TSF_TEST_USER_DIR
    if ($hostExit -ne 0) { throw "Real TSF host failed; see $hostLog" }
    Invoke-Checked $register @('apply-user')
    Write-Host 'Installed: Focus Input mature-engine test. Use Win+Space to select the separate test profile.'
} catch {
    $failure = $_
    & $register remove-user
    Invoke-Machine $true
    throw $failure
}
