#Requires -Version 5.1
<#
.SYNOPSIS
    在桌面创建「专注输入法 一键更新」快捷方式（指向仓库根的 一键更新.cmd）。

.DESCRIPTION
    快捷方式本身不需要管理员权限：构建与校验以普通用户跑，只有「安装到
    Program Files」那一步会自己弹 UAC。所以千万不要勾「以管理员身份运行」，
    否则提权重启出来的 explorer 会带着管理员令牌（安全隐患）。

    图标优先取安装目录里的 focus.ico（多尺寸、已部署），取不到再退回仓库
    里的 resources\icons\focus.ico。

.PARAMETER Name
    快捷方式显示名（不含 .lnk），默认「专注输入法 一键更新」。

.PARAMETER Desktop
    桌面目录，默认取当前用户桌面（自动兼容 OneDrive 重定向）。

.PARAMETER Remove
    删除该快捷方式。

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File scripts\make_shortcut.ps1
#>
[CmdletBinding()]
param(
    [string]$Name = '专注输入法 一键更新',
    [string]$Desktop = [Environment]::GetFolderPath('Desktop'),
    [switch]$Remove
)

$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path -Parent $PSScriptRoot
$target   = Join-Path $repoRoot '一键更新.cmd'
$lnkPath  = Join-Path $Desktop ($Name + '.lnk')

if ($Remove) {
    if (Test-Path -LiteralPath $lnkPath) {
        Remove-Item -LiteralPath $lnkPath -Force
        Write-Host "  已删除 $lnkPath"
    }
    else {
        Write-Host "  本来就不存在：$lnkPath"
    }
    exit 0
}

if (-not (Test-Path -LiteralPath $target)) {
    throw "找不到 $target（本脚本必须放在仓库的 scripts 目录下）"
}

# 图标：安装目录优先，其次仓库资源。
$iconCandidates = @(
    (Join-Path $env:ProgramFiles 'FocusInput\focus.ico'),
    (Join-Path $repoRoot 'resources\icons\focus.ico')
)
$icon = $iconCandidates | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if (-not $icon) {
    $icon = "$env:SystemRoot\System32\shell32.dll"
    Write-Warning '  找不到 focus.ico，退回系统图标'
}

$shell = New-Object -ComObject WScript.Shell
$lnk = $shell.CreateShortcut($lnkPath)
$lnk.TargetPath       = $target
$lnk.WorkingDirectory = $repoRoot   # 必须设：cmd 里用的是 %~dp0，但工作目录影响相对输出
$lnk.IconLocation     = "$icon,0"
$lnk.Description      = '构建 + 安装 + 校验 + 重启 explorer，让新的输入法代码生效'
$lnk.WindowStyle      = 1           # 普通窗口，要能看到构建/校验输出
$lnk.Save()

# 回读校验：不止「文件存在」，而是确认关键字段真的写进去了。
$check = $shell.CreateShortcut($lnkPath)
$problems = @()
if ($check.TargetPath -ne $target)               { $problems += "TargetPath = $($check.TargetPath)" }
if ($check.WorkingDirectory -ne $repoRoot)       { $problems += "WorkingDirectory = $($check.WorkingDirectory)" }
if ($check.IconLocation -ne "$icon,0")           { $problems += "IconLocation = $($check.IconLocation)" }

if ($problems.Count -gt 0) {
    Write-Host '  快捷方式写入不完整：' -ForegroundColor Red
    $problems | ForEach-Object { Write-Host "    $_" }
    exit 1
}

Write-Host "  已创建 $lnkPath"
Write-Host "    目标：$target"
Write-Host "    图标：$icon"
Write-Host '    权限：普通用户（安装那一步会自己弹 UAC，不要勾「以管理员身份运行」）'
