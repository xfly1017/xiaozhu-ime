#Requires -Version 5.1
<#
.SYNOPSIS
    安装「专注输入法」TSF 到 C:\Program Files\FocusInput，并统一注册。

.DESCRIPTION
    这个脚本存在的理由是：之前 HKLM 指向 build-tsf-insertfix、HKCU 指向
    build-tsf-staged，COM 优先 HKCU，导致后续所有修复都没被加载。
    现在无论装多少次，两个 hive 都指向同一个 Program Files 路径。

    必须以管理员身份运行（写 HKLM + Program Files）。

.PARAMETER BuildDir
    构建目录名，默认 build-tsf-g4a。

.PARAMETER InstallDir
    安装目录，默认 C:\Program Files\FocusInput。

.PARAMETER DryRun
    只打印将要执行的动作，不改注册表、不复制文件。

.PARAMETER StaleKeep
    每个模块保留几份 .stale.* 旧备份，默认 2。见 scripts\prune_stale_dll.ps1。

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File scripts\install_tsf.ps1
#>
[CmdletBinding()]
param(
    [string]$BuildDir = 'build-core-release',
    [string]$InstallDir = (Join-Path $env:ProgramFiles 'FocusInput'),
    [switch]$DryRun,
    [int]$StaleKeep = 2,
    [switch]$AllowLegacy
)

$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\legacy_retired.ps1"
Assert-XiaozhuLegacyRetired -AllowLegacy:$AllowLegacy

$Clsid        = '{7F3A1C42-9B5E-4D18-9A2F-6C8D1E4B7735}'
$ProfileGuid  = '{2B6D9E18-4F3C-4A92-BE71-05D83A9622C4}'
$LangId       = '0x00000804'
$CatKeyboard  = '{34745C63-B2F0-4784-8B67-5E12C8701A31}'
$Tip          = '0804:' + $Clsid + $ProfileGuid
$DisplayName  = '专注输入法'

function Assert-Administrator {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = New-Object Security.Principal.WindowsPrincipal($identity)
    if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        throw '需要管理员权限。请右键 PowerShell -> 以管理员身份运行，再执行本脚本。'
    }
}

function Remove-OldRegistration {
    foreach ($hive in @('HKLM:', 'HKCU:')) {
        $clsidPath = "$hive\SOFTWARE\Classes\CLSID\$Clsid"
        if (Test-Path $clsidPath) {
            Write-Host "  移除 $clsidPath"
            if (-not $DryRun) { Remove-Item $clsidPath -Recurse -Force }
        }
        $tipPath = "$hive\SOFTWARE\Microsoft\CTF\TIP\$Clsid"
        if (Test-Path $tipPath) {
            Write-Host "  移除 $tipPath"
            if (-not $DryRun) { Remove-Item $tipPath -Recurse -Force }
        }
    }
}

function Register-ComServer([string]$dllPath) {
    foreach ($hive in @('HKLM:', 'HKCU:')) {
        $clsidPath = "$hive\SOFTWARE\Classes\CLSID\$Clsid"
        if (-not $DryRun) {
            New-Item -Path $clsidPath -Force | Out-Null
            Set-Item -Path $clsidPath -Value $DisplayName
            New-Item -Path "$clsidPath\InprocServer32" -Force | Out-Null
            Set-Item -Path "$clsidPath\InprocServer32" -Value $dllPath
            Set-ItemProperty -Path "$clsidPath\InprocServer32" -Name 'ThreadingModel' -Value 'Apartment'
        }
        Write-Host "  $hive CLSID -> $dllPath"
    }
}

function Register-TsfProfile {
    # 等价于 ITfInputProcessorProfileMgr::RegisterProfile 写入的注册表结构。
    $base = "HKLM:\SOFTWARE\Microsoft\CTF\TIP\$Clsid"
    $profilePath = "$base\LanguageProfile\$LangId\$ProfileGuid"
    if (-not $DryRun) {
        New-Item -Path $profilePath -Force | Out-Null
        Set-ItemProperty -Path $profilePath -Name 'Description' -Value $DisplayName
        # IconFile 决定任务栏输入法图标；不写它系统只能画语言简称「简体」。
        Set-ItemProperty -Path $profilePath -Name 'IconFile' -Value (Join-Path $InstallDir 'focus.ico')
        Set-ItemProperty -Path $profilePath -Name 'IconIndex' -Value 0 -Type DWord
        Set-ItemProperty -Path $profilePath -Name 'Enable' -Value 1 -Type DWord

        # TIP 总开关（微信输入法：REG_SZ "1"）
        Set-ItemProperty -Path $base -Name 'Enable' -Value '1'

        # 能力声明：Category 与 Item 两棵子树都要写，缺一棵系统就不认。
        $capabilities = @(
            $CatKeyboard,                                # KEYBOARD
            '{CCF05DD7-4A87-11D7-A6E2-00065B84435C}',    # INPUTMODECOMPARTMENT
            '{49D2F9CF-1F5E-11D7-A6D3-00065B84435C}',    # UIELEMENTENABLED
            '{25504FB4-7BAB-4BC1-9C69-CF81890F0EF5}'     # SYSTRAYSUPPORT
        )
        foreach ($cap in $capabilities) {
            $category = "$base\Category\Category\$cap"
            New-Item -Path $category -Force | Out-Null
            New-Item -Path "$category\$Clsid" -Force | Out-Null

            $item = "$base\Category\Item\$Clsid"
            New-Item -Path $item -Force | Out-Null
            New-Item -Path "$item\$cap" -Force | Out-Null
        }
    }
    Write-Host "  TSF profile $LangId\$ProfileGuid 已注册"
}

function Add-ToLanguageList {
    if ($DryRun) {
        Write-Host "  [DryRun] 将把 $Tip 加入 zh-Hans-CN"
        return
    }
    $languages = Get-WinUserLanguageList
    $chinese = $languages | Where-Object { $_.LanguageTag -eq 'zh-Hans-CN' } | Select-Object -First 1
    if ($null -eq $chinese) {
        Write-Warning '系统语言列表里没有 zh-Hans-CN，跳过语言列表注册。'
        return
    }
    if ($chinese.InputMethodTips.Contains($Tip)) {
        Write-Host '  语言列表已包含该输入法'
        return
    }
    $chinese.InputMethodTips.Add($Tip)
    Set-WinUserLanguageList -LanguageList $languages -Force
    Write-Host '  已加入 zh-Hans-CN 语言列表'
}

if (-not $DryRun) { Assert-Administrator }

$repoRoot = Split-Path -Parent $PSScriptRoot
$sourceBin = Join-Path (Join-Path $repoRoot $BuildDir) 'bin'

Write-Host "源目录: $sourceBin"
foreach ($required in @('focus_tsf.dll', 'focus-register.exe', 'focus_tsf_engine_probe.exe', 'focus_core_merge.exe', 'resources\share\focus_aosp.dict.yaml', 'resources\share\focus_general.dict.yaml', 'resources\share\focus_shared.dict.yaml')) {
    $path = Join-Path $sourceBin $required
    if (-not (Test-Path $path)) {
        throw "缺少构建产物: $path（先运行 scripts\build_tsf_staged.bat $BuildDir）"
    }
}

Write-Host ''
Write-Host '[1/6] 清理旧注册（HKCU 与 HKLM 会指向不同目录，必须先清）'
Remove-OldRegistration

Write-Host ''
Write-Host "[2/6] 部署到 $InstallDir"
$dllPath = Join-Path $InstallDir 'focus_tsf.dll'

# Windows 允许给「已被进程加载」的 DLL 改名，但不允许删除。
# 于是升级时：先试着删；删不掉就改名腾出文件名，再复制新的。
# 这样 C:\Program Files\FocusInput\focus_tsf.dll 永远是「最新那份」，
# 已加载旧 DLL 的进程继续用各自映射的旧映像，不会崩，也不会挡住升级。
function Deploy-File([string]$source, [string]$target) {
    if (-not (Test-Path $source)) { return }
    if (Test-Path $target) {
        try {
            Remove-Item $target -Force -ErrorAction Stop
        }
        catch {
            $stale = $target + '.stale.' + (Get-Date -Format 'yyyyMMddHHmmss')
            try {
                Rename-Item -Path $target -NewName (Split-Path -Leaf $stale) -Force -ErrorAction Stop
                Write-Host ("    （原文件被占用，已改名为 " + (Split-Path -Leaf $stale) + "）")
            }
            catch {
                Write-Warning ("无法腾出 " + $target + "：" + $_.Exception.Message)
                Write-Warning '  请关闭占用该 DLL 的程序（浏览器/微信/编辑器）后重试。'
                throw
            }
        }
    }
    Copy-Item $source -Destination $target -Force
}

if (-not $DryRun) {
    New-Item -ItemType Directory -Path $InstallDir -Force | Out-Null
    foreach ($name in @('focus_tsf.dll', 'focus-register.exe', 'focus_tsf_engine_probe.exe', 'focus_core_merge.exe', 'focus.ico')) {
        Deploy-File (Join-Path $sourceBin $name) (Join-Path $InstallDir $name)
        if (Test-Path (Join-Path $sourceBin $name)) { Write-Host "  $name" }
    }
    $oldRime = Join-Path $InstallDir 'rime.dll'
    if (Test-Path $oldRime) {
        try { Remove-Item -LiteralPath $oldRime -Force -ErrorAction Stop }
        catch { Write-Warning "旧 rime.dll 仍被进程占用；关闭使用旧输入法的程序后再删除：$oldRime" }
    }
    $resourcesTarget = Join-Path $InstallDir 'resources'
    if (Test-Path $resourcesTarget) {
        try { Remove-Item $resourcesTarget -Recurse -Force -ErrorAction Stop }
        catch { Write-Warning '  资源目录被占用，跳过清理，直接覆盖' }
    }
    Copy-Item (Join-Path $sourceBin 'resources') -Destination $InstallDir -Recurse -Force
    Write-Host '  resources\'

    # 清掉历史遗留的 .stale 副本：按模块保留最近 $StaleKeep 份，其余删除。
    # 这里**不能**图省事全删 —— 刚刚改名腾位的那一份此刻仍被 explorer 映射着，
    # 删除必然共享冲突失败；它本来就属于「最新」，配额制天然把它留下。
    $prunePs1 = Join-Path $PSScriptRoot 'prune_stale_dll.ps1'
    if (Test-Path $prunePs1) {
        & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $prunePs1 `
            -InstallDir $InstallDir -Keep $StaleKeep
    }
    else {
        Write-Warning "  找不到 $prunePs1，跳过旧备份清理"
    }
}
else {
    Write-Host "  [DryRun] 将复制到 $InstallDir"
}

Write-Host ''
Write-Host '[3/6] 注册 COM 服务与 TSF 档案'
# 优先走官方接口 ITfInputProcessorProfileMgr::RegisterProfile —— 它会同时
# 写 CLSID、CTF\TIP、Category 三处结构，且与系统版本对齐。
# 直接用注册表拼容易漏项，所以这里把它当主路径，手写当兜底。
$registered = $false
$registerExe = Join-Path $InstallDir 'focus-register.exe'
if (-not $DryRun -and (Test-Path $registerExe)) {
    & $registerExe install
    if ($LASTEXITCODE -eq 0) {
        $registered = $true
        Write-Host '  focus-register install 成功'
    }
    else {
        Write-Warning "focus-register install 返回 $LASTEXITCODE，回退到直接写注册表"
    }
}

if (-not $registered) {
    Register-ComServer $dllPath
    Register-TsfProfile
}

Write-Host ''
Write-Host '[4/6] 加入用户语言列表'
Add-ToLanguageList

Write-Host ''
Write-Host '[5/6] 预热部署 + 引擎自检（编译词典，只需一次；之后启动是毫秒级）'
if (-not $DryRun) {
    $probe = Join-Path $InstallDir 'focus_tsf_engine_probe.exe'
    $share = Join-Path $InstallDir 'resources\share'
    $userDir = Join-Path $env:APPDATA 'FocusInput'
    New-Item -ItemType Directory -Path $userDir -Force | Out-Null
    # 探针不带 --dump 时的含义：部署 + 打 nihao + 空格上屏，只有真拿到
    # 「你好」才返回 0。所以这个退出码就是一次最小的引擎自检。
    & $probe $share $userDir
    $deployCode = $LASTEXITCODE
    if ($deployCode -ne 0) {
        $hex = '{0:X8}' -f [uint32]($deployCode -band 0xFFFFFFFF)
        Write-Warning "预热部署/自检失败：退出码 $deployCode (0x$hex)"
        Write-Warning '  1=参数错误 2=创建引擎失败 3=初始化失败 4=deploy 失败'
        Write-Warning '  5=建会话失败 6=按键失败 7=无候选 8=上屏不是「你好」'
        Write-Warning '  其它值多为崩溃（0xC0000005 等），请把上面的输出发给开发者。'
    }
    else {
        Write-Host '  部署产物已生成，引擎自检通过（nihao → 你好）'
    }
}

Write-Host ''
Write-Host '[6/6] 校验两个 hive 是否指向同一路径'
$expected = (Join-Path $InstallDir 'focus_tsf.dll')
$mismatch = $false
foreach ($hive in @('HKLM:', 'HKCU:')) {
    $key = "$hive\SOFTWARE\Classes\CLSID\$Clsid\InprocServer32"
    if (Test-Path $key) {
        $actual = (Get-ItemProperty $key).'(default)'
        if ($actual -eq $expected) {
            Write-Host "  $hive OK"
        }
        else {
            Write-Warning "$hive 指向 $actual，应为 $expected"
            $mismatch = $true
        }
    }
    else {
        Write-Warning "$hive 未注册"
        $mismatch = $true
    }
}
if ($mismatch -and -not $DryRun) {
    Write-Warning '注册不一致：请重新运行本脚本，或手动检查上面的路径。'
}

Write-Host ''
Write-Host '完成。'
Write-Host ''
Write-Host '⚠️ 不需要重启电脑。TSF 的 DLL 是「每个进程各加载一份」，'
Write-Host '   只对**新启动**的进程生效 —— 这跟 Windows 是否重启无关。'
Write-Host ''
Write-Host '  立即生效（推荐，普通窗口运行，别用管理员）：'
Write-Host '      scripts\reload_tsf.cmd'
Write-Host '      它会自动重启 explorer.exe（约 2 秒），并列出还需要你手动关掉重开的程序。'
Write-Host ''
Write-Host '  只查看谁还在用旧 DLL：'
Write-Host "      powershell -NoProfile -ExecutionPolicy Bypass -File scripts\reload_tsf.ps1 -NoExplorer"
Write-Host ''
Write-Host 'TSF 日志位于 %APPDATA%\FocusInput\log\tsf-<pid>.log（FOCUS_TSF_PROBE=0 可关闭）。'
