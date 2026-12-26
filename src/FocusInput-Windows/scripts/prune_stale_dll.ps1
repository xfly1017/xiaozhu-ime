#Requires -Version 5.1
<#
.SYNOPSIS
    清理安装目录里的 .stale.* 旧 DLL 备份，每个模块只保留最近 N 份。

.DESCRIPTION
    升级时如果目标 DLL 正被进程加载，Windows 允许改名但不允许删除，
    install_tsf.ps1 就会把它改名成 focus_tsf.dll.stale.<时间戳> 来腾出文件名。
    这些副本不会自己消失：
      - 刚改名的那一份此刻仍被 explorer 映射着 → 删不掉；
      - 等下一轮安装时它已解锁 → 才删得掉。
    所以这里做「配额」而不是「全删」：只保留每个模块最近 N 份，多余的删掉。
    刚刚改名的那一份天然是最新的，永远不会被这一轮误删。

    需要管理员权限（Program Files 对普通用户不可写）。

.PARAMETER InstallDir
    安装目录，默认 C:\Program Files\FocusInput。

.PARAMETER Keep
    每个模块保留几份，默认 2（够覆盖一次回滚，不占地方）。

.PARAMETER DryRun
    只打印将要删除哪些文件，不真删。

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File scripts\prune_stale_dll.ps1 -DryRun
#>
[CmdletBinding()]
param(
    [string]$InstallDir = (Join-Path $env:ProgramFiles 'FocusInput'),
    [int]$Keep = 2,
    [switch]$DryRun
)

$ErrorActionPreference = 'Stop'

if ($Keep -lt 0) { throw "-Keep 不能是负数（收到 $Keep）" }
if (-not (Test-Path $InstallDir)) {
    Write-Host "  目录不存在，跳过：$InstallDir"
    exit 0
}

# 只认我们自己造出来的名字：<模块>.stale.<yyyyMMddHHmmss>
$stale = @(Get-ChildItem -LiteralPath $InstallDir -File -ErrorAction SilentlyContinue |
           Where-Object { $_.Name -match '\.stale\.\d{8,14}$' })

if ($stale.Count -eq 0) {
    Write-Host '  没有旧备份需要清理'
    exit 0
}

$removed = 0
$failed  = 0
$freedMb = 0.0

# 按「.stale. 之前的部分」分组，各模块各自保留 N 份（rime.dll 也走同一套规矩）。
$groups = $stale | Group-Object { ($_.Name -replace '\.stale\.\d{8,14}$', '') }
foreach ($group in $groups) {
    # 时间相同时（同一轮装的两个文件）按文件名兜底，保证顺序稳定。
    $sorted = @($group.Group | Sort-Object -Property `
        @{ Expression = 'LastWriteTime'; Descending = $true },
        @{ Expression = 'Name';          Descending = $true })
    $doomed = @($sorted | Select-Object -Skip $Keep)
    foreach ($file in $doomed) {
        if ($DryRun) {
            Write-Host ('  [DryRun] 将删除 {0} ({1:N0} 字节)' -f $file.Name, $file.Length)
            $removed++
            $freedMb += $file.Length / 1MB
            continue
        }
        try {
            Remove-Item -LiteralPath $file.FullName -Force -ErrorAction Stop
            $removed++
            $freedMb += $file.Length / 1MB
        }
        catch {
            # 还被某个进程映射着 —— 正常现象，下一轮安装再删。
            $failed++
        }
    }
}

if ($DryRun) {
    Write-Host ('  [DryRun] 共 {0} 份旧备份，将删除 {1} 份' -f $stale.Count, $removed)
    exit 0
}

if ($removed -eq 0 -and $failed -eq 0) {
    Write-Host ('  旧备份 {0} 份，都在配额内（每模块保留 {1} 份）' -f $stale.Count, $Keep)
}
else {
    $msg = '  旧备份：删除 {0} 份，释放 {1:N1} MB' -f $removed, $freedMb
    if ($failed -gt 0) { $msg += ('，{0} 份仍被占用（下次更新再删）' -f $failed) }
    Write-Host $msg
}
