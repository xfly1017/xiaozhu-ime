#Requires -Version 5.1
<#
.SYNOPSIS
    一键更新：构建 → 提权安装 → 校验 → 重启 explorer 让新 DLL 生效。

.DESCRIPTION
    把以前要手动跑的两条命令（install_tsf.cmd、reload_tsf.cmd）合成一条。

    关键设计：**只有安装那一步提权**，重启 explorer 仍在本进程（普通权限）里做。
    为什么不能整段提权 —— 提权重启出来的 explorer 会带着管理员令牌，之后从
    资源管理器里双击启动的**任何**程序都会继承它，属于安全隐患。

    判断安装成败不看退出码，只看**最终状态**（注册表指向 + 文件时间戳）。
    退出码会被预热部署、探针崩溃之类的旁支污染，状态不会。

.PARAMETER SkipBuild
    跳过构建，直接安装 build-tsf-g4a\bin 里现有的产物。

.PARAMETER NoExplorer
    安装完成后不重启 explorer（只列清单）。

.PARAMETER InstallDir
    安装目录，默认 C:\Program Files\FocusInput。

.EXAMPLE
    .\一键更新.cmd

.EXAMPLE
    .\一键更新.cmd -SkipBuild -NoExplorer
#>
[CmdletBinding()]
param(
    [switch]$SkipBuild,
    [switch]$NoExplorer,
    [string]$InstallDir = (Join-Path $env:ProgramFiles 'FocusInput'),
    [switch]$AllowLegacy
)

$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\legacy_retired.ps1"
Assert-XiaozhuLegacyRetired -AllowLegacy:$AllowLegacy

$root       = Split-Path $PSScriptRoot -Parent
$buildDir   = 'build-core-release'
$buildBin   = Join-Path $root "$buildDir\bin"
$buildDll   = Join-Path $buildBin 'focus_tsf.dll'
$targetDll  = Join-Path $InstallDir 'focus_tsf.dll'
$installPs1 = Join-Path $PSScriptRoot 'install_tsf.ps1'
$reloadPs1  = Join-Path $PSScriptRoot 'reload_tsf.ps1'
$clsid      = '{7F3A1C42-9B5E-4D18-9A2F-6C8D1E4B7735}'

function Step([string]$tag, [string]$text) {
    Write-Host ''
    Write-Host "[$tag] $text" -ForegroundColor Cyan
}
function Ok([string]$text)   { Write-Host "  OK   $text" -ForegroundColor Green }
function Bad([string]$text)  { Write-Host "  FAIL $text" -ForegroundColor Red }
function Dim([string]$text)  { Write-Host "     $text" -ForegroundColor DarkGray }

# 注册表里 DLL 的实际指向。'(default)' 是 (Default) 值的名字。
function Get-RegisteredDll([string]$hive) {
    $key = "$hive\SOFTWARE\Classes\CLSID\$clsid\InprocServer32"
    if (-not (Test-Path $key)) { return $null }
    $v = (Get-ItemProperty -Path $key -ErrorAction SilentlyContinue).'(default)'
    if ([string]::IsNullOrWhiteSpace($v)) { return $null }
    return $v
}

Write-Host '==============================================================='
Write-Host ' 专注输入法 · 一键更新'
Write-Host '==============================================================='

# ---- 1. 构建 ---------------------------------------------------------------
$buildOk = $false
if ($SkipBuild) {
    Step '1/4' '构建 —— 已跳过（-SkipBuild）'
    if (Test-Path $buildDll) { $buildOk = $true }
    else { Bad "找不到 $buildDll，无法跳过构建。请去掉 -SkipBuild 重跑。" }
}
else {
    Step '1/4' '构建（增量；没改代码时几秒就过）'
    $builder = Join-Path $PSScriptRoot 'build_tsf_staged.bat'
    if (-not (Test-Path $builder)) {
        Bad "找不到 $builder"
    }
    else {
        $sw = [System.Diagnostics.Stopwatch]::StartNew()
        # cmake/ninja 打的是 UTF-8，PS 5.1 默认按控制台代码页（GBK）解码会整段乱码。
        # 只在**捕获**这一段临时切 UTF-8，随后立刻还原 —— 全局改的话本脚本自己
        # 的中文输出也会被编成 UTF-8，在别处捕获时反而全乱。
        $prevEnc = [Console]::OutputEncoding
        try { [Console]::OutputEncoding = [System.Text.Encoding]::UTF8 } catch { }
        $buildOut = & "$env:ComSpec" /c "`"$builder`" $buildDir" 2>&1
        $code = $LASTEXITCODE
        try { [Console]::OutputEncoding = $prevEnc } catch { }
        $sw.Stop()

        if ($code -eq 0 -and (Test-Path $buildDll)) {
            $buildOk = $true
            Ok ("构建成功（{0:N1} 秒）" -f $sw.Elapsed.TotalSeconds)
        }
        else {
            Bad "构建失败，退出码 $code（1=cmake 配置/编译错，3~6=产物缺失）。未安装。"
            Dim '---- 构建输出（末 25 行）----'
            $buildOut | Select-Object -Last 25 | ForEach-Object { Dim $_ }
        }
    }
}

if (-not $buildOk) {
    Write-Host ''
    Write-Host '已中止：没有可安装的新 DLL。' -ForegroundColor Red
    exit 1
}

$buildInfo = Get-Item $buildDll
Dim ('{0}   {1}   {2} 字节' -f $buildDll,
     $buildInfo.LastWriteTime.ToString('MM-dd HH:mm:ss'), $buildInfo.Length)

# ---- 2. 提权安装（子进程，等待结束） ---------------------------------------
# 产物没变就不该再弹一次 UAC：文件大小/时间与已装的一致、且两处注册表都指向
# 安装目录，说明这步是多余的，直接去重载。反复双击本文件也不会烦人。
$needInstall = $true
if ((Test-Path $targetDll) -and (Test-Path (Join-Path $InstallDir 'focus.ico'))) {
    $t = Get-Item $targetDll
    $sameFile = ($t.Length -eq $buildInfo.Length) -and
                ($t.LastWriteTime -ge $buildInfo.LastWriteTime.AddSeconds(-1))
    $sameReg  = ((Get-RegisteredDll 'HKLM:') -eq $targetDll) -and
                ((Get-RegisteredDll 'HKCU:') -eq $targetDll)
    if ($sameFile -and $sameReg) { $needInstall = $false }
}

if (-not $needInstall) {
    Step '2/4' '安装 —— 产物与注册表都已是目标状态，跳过（不弹 UAC）'
}
else {
    Step '2/4' '安装到 Program Files（会弹一次 UAC，点「是」）'

    if (-not (Test-Path $installPs1)) {
        Bad "找不到 $installPs1"
        exit 1
    }

    # 提权窗口一结束就关，看不到输出。所以用 Transcript 落盘，装完把尾部打回来。
    $stamp       = Get-Date -Format 'HHmmss'
    $installLog  = Join-Path $env:TEMP "focus-install-$stamp.log"
    $wrapperPath = Join-Path $env:TEMP "focus-install-wrapper-$stamp.ps1"
    $wrapperBody = @"
`$ErrorActionPreference = 'Continue'
try { Start-Transcript -Path '$installLog' -Force | Out-Null } catch { }
try {
    & '$installPs1'
} catch {
    Write-Host ('[wrapper] 安装脚本抛错: ' + `$_)
} finally {
    try { Stop-Transcript | Out-Null } catch { }
}
"@
    Set-Content -LiteralPath $wrapperPath -Value $wrapperBody -Encoding UTF8

    $elevated = $null
    try {
        $elevated = Start-Process -FilePath 'powershell.exe' `
            -Verb RunAs -Wait -PassThru `
            -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $wrapperPath)
    }
    catch {
        Bad '提权被取消或失败（UAC 里点了「否」？）。未安装。'
        Dim $_.Exception.Message
        Remove-Item -LiteralPath $wrapperPath -Force -ErrorAction SilentlyContinue
        exit 1
    }
    if ($elevated) { Ok "安装进程已退出（exitcode $($elevated.ExitCode)）" }

    if (Test-Path $installLog) {
        Dim '---- 安装输出（末 12 行）----'
        Get-Content -LiteralPath $installLog | Select-Object -Last 12 | ForEach-Object { Dim $_ }
        Remove-Item -LiteralPath $installLog -Force -ErrorAction SilentlyContinue
    }
    Remove-Item -LiteralPath $wrapperPath -Force -ErrorAction SilentlyContinue
}

# Elevated PowerShell may belong to a different administrator account. Always
# repair the interactive user's HKCU registration from this unelevated process.
$userRegister = Join-Path $InstallDir 'focus-register.exe'
if (Test-Path $userRegister) {
    & $userRegister update-user-com
    if ($LASTEXITCODE -ne 0) {
        Bad '当前用户 COM 注册更新失败'
        exit 2
    }
}

# ---- 3. 校验最终状态（不看退出码） ----------------------------------------
Step '3/4' '校验（以实际状态为准）'
$problems = @()

if (-not (Test-Path $targetDll)) {
    $problems += '安装目录里没有 focus_tsf.dll'
}
else {
    $targetInfo = Get-Item $targetDll
    # 允许 2 分钟容差；关键是不能明显旧于 build。
    if ($targetInfo.LastWriteTime -lt $buildInfo.LastWriteTime.AddMinutes(-2)) {
        $problems += ('已装 DLL 比 build 旧：装 {0:HH:mm:ss} / build {1:HH:mm:ss}（复制没成功？）' -f `
                      $targetInfo.LastWriteTime, $buildInfo.LastWriteTime)
    }
    elseif ($targetInfo.Length -ne $buildInfo.Length) {
        $problems += ('已装 DLL 大小 {0} ≠ build {1}（还是旧文件）' -f $targetInfo.Length, $buildInfo.Length)
    }
    else {
        Ok ('DLL 已更新：{0}  {1} 字节' -f $targetInfo.LastWriteTime.ToString('MM-dd HH:mm:ss'), $targetInfo.Length)
    }
}

foreach ($hive in @('HKLM:', 'HKCU:')) {
    $registered = Get-RegisteredDll $hive
    if (-not $registered) {
        $problems += "$hive 未注册 InprocServer32"
    }
    elseif ($registered -ne $targetDll) {
        $problems += "$hive 指向 $registered，应为 $targetDll"
    }
    else {
        Ok "$hive 指向正确"
    }
}

if (Test-Path (Join-Path $InstallDir 'focus.ico')) {
    Ok '输入指示器图标 focus.ico 已部署'
}
else {
    $problems += '缺少 focus.ico（任务栏图标会退回「简体」）'
}

# 旧备份配额：.stale.* 只在**提权安装**那一步删得掉，这里只做展示。
$staleFiles = @(Get-ChildItem -LiteralPath $InstallDir -File -ErrorAction SilentlyContinue |
                Where-Object { $_.Name -match '\.stale\.\d{8,14}$' })
if ($staleFiles.Count -gt 0) {
    $mb = ($staleFiles | Measure-Object -Property Length -Sum).Sum / 1MB
    Dim ('旧备份 {0} 份 / {1:N1} MB（每模块保留最新 2 份，多余的在下次安装时删除）' -f `
         $staleFiles.Count, $mb)
}

if ($problems.Count -gt 0) {
    Write-Host ''
    foreach ($p in $problems) { Bad $p }
    Write-Host ''
    Write-Host '安装不完整，已中止（不会去动 explorer）。' -ForegroundColor Red
    exit 2
}

# ---- 4. 让新 DLL 生效（普通权限！） ---------------------------------------
Step '4/4' '让新 DLL 生效'
# 用子进程调用：reload_tsf.ps1 里有 exit，直接 & 会把本进程一起结束掉。
if ($NoExplorer) {
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $reloadPs1 -NoExplorer
}
else {
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $reloadPs1
}

Write-Host ''
Write-Host '==============================================================='
Write-Host ' 完成。'
Write-Host '   - 任务栏「中」：左键切中英，右键出菜单'
Write-Host '   - 浏览器 / 微信 等要各自关掉重开才会用新代码（不用重启电脑）'
Write-Host '   - TSF 日志：%APPDATA%\FocusInput\log\tsf-<pid>.log'
Write-Host '==============================================================='
