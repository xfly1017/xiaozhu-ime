#Requires -Version 5.1
<#
.SYNOPSIS
    卸载「专注输入法」TSF：移除语言列表项、清理 HKLM/HKCU 注册。

.DESCRIPTION
    用于两种情况：
      1. 正常卸载；
      2. 清理历史上被写到多个 build 目录的脏注册
         （HKLM 与 HKCU 指向不同路径时，COM 会优先用 HKCU 的旧 DLL）。

    默认保留 %APPDATA%\FocusInput 中的用户词库，加 -RemoveUserData 才删除。

.PARAMETER RemoveUserData
    同时删除 %APPDATA%\FocusInput（用户词库、部署产物、日志）。

.PARAMETER RemoveInstallDir
    同时删除 C:\Program Files\FocusInput。

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File scripts\uninstall_tsf.ps1
#>
[CmdletBinding()]
param(
    [string]$InstallDir = (Join-Path $env:ProgramFiles 'FocusInput'),
    [switch]$RemoveUserData,
    [switch]$RemoveInstallDir,
    [switch]$DryRun
)

$ErrorActionPreference = 'Stop'

$Clsid       = '{7F3A1C42-9B5E-4D18-9A2F-6C8D1E4B7735}'
$ProfileGuid = '{2B6D9E18-4F3C-4A92-BE71-05D83A9622C4}'
$Tip         = '0804:' + $Clsid + $ProfileGuid

function Assert-Administrator {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = New-Object Security.Principal.WindowsPrincipal($identity)
    if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        throw '需要管理员权限。请右键 PowerShell -> 以管理员身份运行，再执行本脚本。'
    }
}

if (-not $DryRun) { Assert-Administrator }

Write-Host '[1/4] 从用户语言列表移除'
if ($DryRun) {
    Write-Host "  [DryRun] 将移除 $Tip"
}
else {
    $languages = Get-WinUserLanguageList
    $changed = $false
    foreach ($language in $languages) {
        if ($language.InputMethodTips.Contains($Tip)) {
            $language.InputMethodTips.Remove($Tip)
            $changed = $true
        }
    }
    if ($changed) {
        Set-WinUserLanguageList -LanguageList $languages -Force
        Write-Host '  已移除'
    }
    else {
        Write-Host '  语言列表中没有该输入法'
    }
}

Write-Host ''
Write-Host '[2/4] 注销 COM 服务与 TSF 档案'
foreach ($hive in @('HKLM:', 'HKCU:')) {
    foreach ($path in @(
        "$hive\SOFTWARE\Classes\CLSID\$Clsid",
        "$hive\SOFTWARE\Microsoft\CTF\TIP\$Clsid"
    )) {
        if (Test-Path $path) {
            Write-Host "  移除 $path"
            if (-not $DryRun) { Remove-Item $path -Recurse -Force }
        }
    }
}

Write-Host ''
Write-Host '[3/4] 安装目录'
if ($RemoveInstallDir) {
    if (Test-Path $InstallDir) {
        Write-Host "  删除 $InstallDir"
        if (-not $DryRun) {
            try {
                Remove-Item $InstallDir -Recurse -Force
            }
            catch {
                Write-Warning "删除失败（可能有进程正在使用）：$($_.Exception.Message)"
            }
        }
    }
}
else {
    Write-Host "  保留 $InstallDir（加 -RemoveInstallDir 才删除）"
}

Write-Host ''
Write-Host '[4/4] 用户数据'
$userDir = Join-Path $env:APPDATA 'FocusInput'
if ($RemoveUserData) {
    if (Test-Path $userDir) {
        Write-Host "  删除 $userDir"
        if (-not $DryRun) { Remove-Item $userDir -Recurse -Force }
    }
}
else {
    Write-Host "  保留 $userDir（加 -RemoveUserData 才删除）"
}

Write-Host ''
Write-Host '完成。已加载该 DLL 的进程需要退出重开才会真正释放。'
