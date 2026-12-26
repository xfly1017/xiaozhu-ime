# 安装小住。机器级注册和开机项必须提权成功，否则安装视为未完成。
[CmdletBinding()]
param(
    [switch]$Machine,
    [string]$SourceRoot = ''
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'lib\Xiaozhu.ps1')

$LogDir = Join-Path $env:LOCALAPPDATA 'XiaozhuIME\logs'
$Log = Join-Path $LogDir 'install-log.txt'
New-Item -ItemType Directory -Force -Path $LogDir | Out-Null

function Write-Log([string]$Message) {
    $line = '{0} {1}' -f (Get-Date -Format 'HH:mm:ss'), $Message
    Add-Content -LiteralPath $Log -Value $line -Encoding utf8
    Write-Host $line
}

function Get-SourceRoot {
    if ($SourceRoot -and (Test-Path -LiteralPath (Join-Path $SourceRoot 'WeaselServer.exe'))) { return $SourceRoot }
    $bundled = Join-Path $PSScriptRoot 'runtime'
    if (Test-Path -LiteralPath (Join-Path $bundled 'WeaselServer.exe')) { return $bundled }
    $official = 'C:\Program Files\Rime\weasel-0.17.4'
    if (Test-Path -LiteralPath (Join-Path $official 'WeaselServer.exe')) { return $official }
    throw '找不到 Weasel 运行文件。安装包需要自带 runtime 目录。'
}

function Stop-WeaselServer {
    $procs = @(Get-CimInstance Win32_Process -Filter "Name='WeaselServer.exe'" -ErrorAction SilentlyContinue)
    foreach ($proc in $procs) {
        Write-Log ("stopping " + $proc.ProcessId + " " + $proc.ExecutablePath)
        Stop-Process -Id $proc.ProcessId -ErrorAction SilentlyContinue
    }
    $deadline = (Get-Date).AddSeconds(8)
    while ((Get-Process WeaselServer -ErrorAction SilentlyContinue) -and (Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 200
    }
    if (Get-Process WeaselServer -ErrorAction SilentlyContinue) {
        throw 'WeaselServer 仍在运行，安装停止，没有覆盖正在使用的文件。'
    }
}

function Test-ImageMachine([string]$Path, [int]$Expected) {
    if (-not (Test-Path -LiteralPath $Path)) { return $false }
    $bytes = [IO.File]::ReadAllBytes($Path)
    $offset = [BitConverter]::ToInt32($bytes, 0x3C)
    $imageMachine = [int][BitConverter]::ToUInt16($bytes, $offset + 4)
    return $imageMachine -eq $Expected
}

function Start-PreviousServer {
    $previous = Join-Path $env:ProgramFiles 'XiaozhuIME\WeaselServer.exe'
    if (-not (Get-Process WeaselServer -ErrorAction SilentlyContinue) -and (Test-Path -LiteralPath $previous)) {
        Start-Process -FilePath $previous -WorkingDirectory (Split-Path $previous) | Out-Null
        Write-Log 'restarted previous server after failed install'
    }
}

function Assert-OneServer([string]$Expected) {
    $procs = @(Get-CimInstance Win32_Process -Filter "Name='WeaselServer.exe'")
    if ($procs.Count -ne 1) { throw "安装未完成：WeaselServer 数量是 $($procs.Count)，应该是 1。" }
    if ($procs[0].ExecutablePath -ne $Expected) {
        throw "安装未完成：服务路径是 $($procs[0].ExecutablePath)，应该是 $Expected。"
    }
}

if (-not $Machine) {
    if (Test-Path -LiteralPath $Log) { Remove-Item -LiteralPath $Log -Force }
    Write-Log 'requesting elevation'
    $arguments = '-NoProfile -ExecutionPolicy Bypass -File "' + $PSCommandPath + '" -Machine'
    if ($SourceRoot) { $arguments += ' -SourceRoot "' + $SourceRoot + '"' }
    try {
        $process = Start-Process -FilePath powershell.exe -ArgumentList $arguments -Verb RunAs -Wait -PassThru
    } catch {
        Write-Log ("ELEVATION_FAILED " + $_.Exception.Message)
        Write-Host '安装未完成：没有获得管理员权限。开机项和机器级注册没有修改。'
        exit 1
    }
    Write-Log ("elevation_exit=" + $process.ExitCode)
    if ($process.ExitCode -ne 0) {
        Start-PreviousServer
        Write-Host '安装未完成：提权安装失败或被取消。开机项和机器级注册没有改成小住。'
        exit 1
    }
    $dest = Join-Path $env:ProgramFiles 'XiaozhuIME'
    $server = Join-Path $dest 'WeaselServer.exe'
    $deployer = Join-Path $PSScriptRoot 'tools\deploy_user.exe'
    if (-not (Test-Path -LiteralPath $server)) { throw "安装未完成：找不到 $server" }
    if (-not (Test-Path -LiteralPath $deployer)) { throw "安装未完成：找不到 $deployer" }
    Write-Log 'deploy as user'
    $deploy = Start-Process -FilePath $deployer -Wait -PassThru -WindowStyle Hidden
    Write-Log ("deploy_exit=" + $deploy.ExitCode)
    if ($deploy.ExitCode -ne 0) {
        Start-PreviousServer
        throw "安装未完成：部署退出码 $($deploy.ExitCode)"
    }
    $registered = (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Run').WeaselServer
    $expectedRun = '"' + $server + '"'
    if ($registered -ne $expectedRun) {
        Start-PreviousServer
        throw "安装未完成：开机项是 [$registered]，应该是 [$expectedRun]"
    }
    Start-Process -FilePath $server -WorkingDirectory $dest | Out-Null
    $alive = $false
    for ($i = 0; $i -lt 50; $i++) {
        Start-Sleep -Milliseconds 100
        if (Get-Process WeaselServer -ErrorAction SilentlyContinue) { $alive = $true; break }
    }
    if (-not $alive) { throw '安装未完成：服务没有启动。' }
    Assert-OneServer $server
    $built = Join-Path $env:APPDATA 'Rime\build\weasel.yaml'
    $scheme = Select-String -Path $built -Pattern 'color_scheme: xiaozhu' -SimpleMatch
    if (-not $scheme) { throw '安装未完成：部署结果里没有小住配色。' }
    Write-Log 'install_done'
    Write-Host '安装完成。开机只启动小住目录里的 WeaselServer。'
    exit 0
}

try {
    Write-Log ("elevated user=" + $env:USERNAME)
    $source = Get-SourceRoot
    $dest = Join-Path $env:ProgramFiles 'XiaozhuIME'
    $backupRoot = Join-Path $env:LOCALAPPDATA ('XiaozhuIME\backups\' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
    $configBackup = Join-Path $backupRoot 'rime-config'
    Backup-RimeConfig -Source (Join-Path $env:APPDATA 'Rime') -Destination $configBackup
    Test-BackupComplete $configBackup
    Set-Content -LiteralPath (Join-Path $env:LOCALAPPDATA 'XiaozhuIME\last-backup.txt') -Value $backupRoot -Encoding utf8
    Write-Log "backup=$backupRoot"
    Write-Log "source=$source"
    $server = Join-Path $dest 'WeaselServer.exe'
    $client64 = Join-Path $dest 'weaselx64.dll'
    $client86 = Join-Path $dest 'weasel.dll'
    $destReady = (Test-Path -LiteralPath $server) -and (Test-ImageMachine $client64 0x8664) -and (Test-ImageMachine $client86 0x14C)
    if ($destReady) {
        Write-Log 'dest clients already in place; skip copy'
    } else {
        if ($source -eq $dest) { throw '安装未完成：安装目录里的客户端文件不对。' }
        Stop-WeaselServer
        New-Item -ItemType Directory -Force -Path $dest | Out-Null
        & robocopy $source $dest /E /R:1 /W:1 /NFL /NDL /NP /XJ | Out-Null
        if ($LASTEXITCODE -ge 8) { throw "复制运行文件失败：$LASTEXITCODE" }
        if (-not ((Test-Path -LiteralPath $server) -and (Test-ImageMachine $client64 0x8664) -and (Test-ImageMachine $client86 0x14C))) {
            throw '安装未完成：复制后的客户端位数不对。'
        }
    }
    $clsid = '{A3F4CDED-B1E9-41EE-9CA6-7B4D0DE6CB0A}'
    & reg add "HKLM\SOFTWARE\Classes\CLSID\$clsid\InprocServer32" /ve /d $client64 /f | Out-Null
    & reg add "HKLM\SOFTWARE\Classes\CLSID\$clsid\InprocServer32" /v ThreadingModel /d Apartment /f | Out-Null
    & reg add "HKLM\SOFTWARE\WOW6432Node\Classes\CLSID\$clsid\InprocServer32" /ve /d $client86 /f | Out-Null
    & reg add "HKLM\SOFTWARE\WOW6432Node\Classes\CLSID\$clsid\InprocServer32" /v ThreadingModel /d Apartment /f | Out-Null
    if ($LASTEXITCODE -ne 0) { throw '安装未完成：机器级客户端注册失败。' }
    & reg delete "HKCU\Software\Classes\CLSID\$clsid\InprocServer32" /f | Out-Null
    & reg delete "HKCU\Software\Classes\WOW6432Node\CLSID\$clsid\InprocServer32" /f | Out-Null
    $expectedRun = '"' + $server + '"'
    Set-ItemProperty -Path 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Run' -Name WeaselServer -Value $expectedRun
    $writtenRun = (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Run').WeaselServer
    if ($writtenRun -ne $expectedRun) { throw "安装未完成：开机项写成了 [$writtenRun]" }
    foreach ($weaselKey in @(
        'HKLM:\SOFTWARE\Rime\Weasel',
        'HKLM:\SOFTWARE\WOW6432Node\Rime\Weasel'
    )) {
        if (-not (Test-Path -LiteralPath $weaselKey)) { New-Item -Path $weaselKey -Force | Out-Null }
        Set-ItemProperty -Path $weaselKey -Name WeaselRoot -Value $dest
        Set-ItemProperty -Path $weaselKey -Name ServerExecutable -Value 'WeaselServer.exe'
        Write-Log "weasel_root=$dest via $weaselKey"
    }
    $profileRoot = "HKLM:\SOFTWARE\Microsoft\CTF\TIP\$clsid\LanguageProfile"
    Get-ChildItem $profileRoot -Recurse -ErrorAction SilentlyContinue | ForEach-Object {
        $desc = (Get-ItemProperty $_.PSPath -ErrorAction SilentlyContinue).Description
        if ($desc -eq '小狼毫' -or $desc -eq '小住') {
            Set-ItemProperty $_.PSPath -Name Description -Value '小住'
            Set-ItemProperty $_.PSPath -Name IconFile -Value $client64
        }
    }
    $overlay = Join-Path $PSScriptRoot 'overlay'
    $user = Join-Path $env:APPDATA 'Rime'
    Copy-Item -Force (Join-Path $overlay 'weasel.custom.yaml') (Join-Path $user 'weasel.custom.yaml')
    Copy-Item -Force (Join-Path $overlay 'rime_ice.custom.yaml') (Join-Path $user 'rime_ice.custom.yaml')
    $lua = Join-Path $user 'lua'
    New-Item -ItemType Directory -Force -Path $lua | Out-Null
    Copy-Item -Force (Join-Path $overlay 'lua\*.lua') $lua
    $focus = '{7F3A1C42-9B5E-4D18-9A2F-6C8D1E4B7735}'
    foreach ($key in @(
        "HKCU\Software\Classes\CLSID\$focus\InprocServer32",
        "HKCU\Software\Classes\WOW6432Node\CLSID\$focus\InprocServer32",
        "HKLM\SOFTWARE\Classes\CLSID\$focus\InprocServer32",
        "HKLM\SOFTWARE\WOW6432Node\Classes\CLSID\$focus\InprocServer32"
    )) {
        & reg delete $key /f | Out-Null
        Write-Log "retired $key"
    }
    schtasks /Delete /TN "XiaozhuIME Server" /F | Out-Null
    $product = @"
小住输入法测试版
架构：官方 Weasel 0.17.4 + 其自带 librime 1.13.1 + 雾凇拼音
安装时间：$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')
运行目录：$dest
"@
    [IO.File]::WriteAllText((Join-Path $dest 'PRODUCT.txt'), $product, [Text.UTF8Encoding]::new($false))
    Stop-WeaselServer
    Write-Log 'machine_done'
    exit 0
} catch {
    Write-Log ("ERROR " + $_.Exception.Message)
    Write-Host ("安装未完成：" + $_.Exception.Message)
    exit 1
}
