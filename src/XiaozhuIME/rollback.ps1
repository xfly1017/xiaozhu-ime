# 回退到本机已安装的官方 Weasel。
# 不重新启用专注输入法，也不用旧备份覆盖个人词库。
[CmdletBinding()]
param(
    [switch]$Machine,
    [string]$Backup = ''
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'lib\Xiaozhu.ps1')

$LogDir = Join-Path $env:LOCALAPPDATA 'XiaozhuIME\logs'
$Log = Join-Path $LogDir 'rollback-log.txt'
New-Item -ItemType Directory -Force -Path $LogDir | Out-Null

function Write-Log([string]$Message) {
    $line = '{0} {1}' -f (Get-Date -Format 'HH:mm:ss'), $Message
    Add-Content -LiteralPath $Log -Value $line -Encoding utf8
    Write-Host $line
}

function Get-BackupRoot {
    if ($Backup) { return $Backup }
    $pointer = Join-Path $env:LOCALAPPDATA 'XiaozhuIME\last-backup.txt'
    if (-not (Test-Path -LiteralPath $pointer)) { throw '回退未完成：没有找到安装前备份。' }
    return (Get-Content -LiteralPath $pointer -Raw).Trim()
}

if (-not $Machine) {
    if (Test-Path -LiteralPath $Log) { Remove-Item -LiteralPath $Log -Force }
    $root = Get-BackupRoot
    $arguments = '-NoProfile -ExecutionPolicy Bypass -File "' + $PSCommandPath + '" -Machine -Backup "' + $root + '"'
    try {
        $process = Start-Process -FilePath powershell.exe -ArgumentList $arguments -Verb RunAs -Wait -PassThru
    } catch {
        Write-Host '回退未完成：没有获得管理员权限。'
        exit 1
    }
    if ($process.ExitCode -ne 0) {
        Write-Host '回退未完成：提权回退失败或被取消。'
        exit 1
    }
    $config = Join-Path $root 'rime-config'
    Restore-RimeConfig -Backup $config -Destination (Join-Path $env:APPDATA 'Rime')
    Get-Process WeaselServer -ErrorAction SilentlyContinue | Stop-Process
    $deadline = (Get-Date).AddSeconds(8)
    while ((Get-Process WeaselServer -ErrorAction SilentlyContinue) -and (Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 200
    }
    $official = 'C:\Program Files\Rime\weasel-0.17.4\WeaselServer.exe'
    Start-Process -FilePath $official -WorkingDirectory (Split-Path $official) | Out-Null
    $tip = $script:XiaozhuFocusTip
    $languages = Get-WinUserLanguageList
    $chinese = $languages | Where-Object { $_.LanguageTag -eq 'zh-Hans-CN' } | Select-Object -First 1
    if ($chinese -and $chinese.InputMethodTips.Contains($tip)) {
        [void]$chinese.InputMethodTips.Remove($tip)
        Set-WinUserLanguageList -LanguageList $languages -Force
        Write-Log 'removed focus tip'
    }
    $procs = @(Get-CimInstance Win32_Process -Filter "Name='WeaselServer.exe'")
    if ($procs.Count -ne 1 -or $procs[0].ExecutablePath -ne $official) {
        throw '回退未完成：官方服务没有成为唯一的 WeaselServer。'
    }
    Write-Log 'rollback_done'
    Write-Host '已回退到官方 Weasel。个人词库没有用备份覆盖。'
    exit 0
}

try {
    $root = Get-BackupRoot
    Test-BackupComplete (Join-Path $root 'rime-config')
    $official = 'C:\Program Files\Rime\weasel-0.17.4\WeaselServer.exe'
    $x64 = 'C:\Windows\System32\weasel.dll'
    $x86 = 'C:\Windows\SysWOW64\weasel.dll'
    foreach ($path in @($official, $x64, $x86)) {
        if (-not (Test-Path -LiteralPath $path)) { throw "回退未完成：找不到官方文件 $path" }
    }
    Get-Process WeaselServer -ErrorAction SilentlyContinue | Stop-Process
    $deadline = (Get-Date).AddSeconds(8)
    while ((Get-Process WeaselServer -ErrorAction SilentlyContinue) -and (Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 200
    }
    $clsid = '{A3F4CDED-B1E9-41EE-9CA6-7B4D0DE6CB0A}'
    & reg add "HKLM\SOFTWARE\Classes\CLSID\$clsid\InprocServer32" /ve /d $x64 /f | Out-Null
    & reg add "HKLM\SOFTWARE\Classes\CLSID\$clsid\InprocServer32" /v ThreadingModel /d Apartment /f | Out-Null
    & reg add "HKLM\SOFTWARE\WOW6432Node\Classes\CLSID\$clsid\InprocServer32" /ve /d $x86 /f | Out-Null
    & reg add "HKLM\SOFTWARE\WOW6432Node\Classes\CLSID\$clsid\InprocServer32" /v ThreadingModel /d Apartment /f | Out-Null
    $expectedRun = '"' + $official + '"'
    Set-ItemProperty -Path 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Run' -Name WeaselServer -Value $expectedRun
    $writtenRun = (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Run').WeaselServer
    if ($writtenRun -ne $expectedRun) { throw "回退未完成：开机项写成了 [$writtenRun]" }
    $officialRoot = Split-Path $official
    foreach ($weaselKey in @(
        'HKLM:\SOFTWARE\Rime\Weasel',
        'HKLM:\SOFTWARE\WOW6432Node\Rime\Weasel'
    )) {
        if (-not (Test-Path -LiteralPath $weaselKey)) { New-Item -Path $weaselKey -Force | Out-Null }
        Set-ItemProperty -Path $weaselKey -Name WeaselRoot -Value $officialRoot
        Set-ItemProperty -Path $weaselKey -Name ServerExecutable -Value 'WeaselServer.exe'
    }
    & reg delete "HKCU\Software\Classes\CLSID\$clsid\InprocServer32" /f | Out-Null
    & reg delete "HKCU\Software\Classes\WOW6432Node\CLSID\$clsid\InprocServer32" /f | Out-Null
    $profileRoot = "HKLM:\SOFTWARE\Microsoft\CTF\TIP\$clsid\LanguageProfile"
    Get-ChildItem $profileRoot -Recurse -ErrorAction SilentlyContinue | ForEach-Object {
        $desc = (Get-ItemProperty $_.PSPath -ErrorAction SilentlyContinue).Description
        if ($desc -eq '小住') { Set-ItemProperty $_.PSPath -Name Description -Value '小狼毫' }
    }
    Write-Log 'machine_rollback_done'
    exit 0
} catch {
    Write-Log ("ERROR " + $_.Exception.Message)
    Write-Host ("回退未完成：" + $_.Exception.Message)
    exit 1
}
