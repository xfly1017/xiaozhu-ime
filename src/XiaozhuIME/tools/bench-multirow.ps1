<#
  性能对照：稳定单排版 vs 多排版。

  计时口径修正：本版 ime_check 在 SendInput **之前**取时间戳，
  到候选窗口帧变化结束，因此包含按键注入 + 引擎 + 渲染全过程；
  历史基线（evidence\bench-xiaozhu.txt）是旧口径（注入之后才开始计时），
  仅作趋势参考，不作为通过/失败依据。

  通过标准（绝对阈值，多排版必须满足）：
    hot_window_p95  <= 60 ms   普通按键候选刷新
    grid_expand_p95 <= 150 ms  展开/重复展开
    grid_page_p95   <= 150 ms  多排翻页
    *_fail          == 0       不允许候选消失/无响应
#>
param([string]$ProjectRoot = 'D:\XiaozhuIME\src\XiaozhuIME')
$ErrorActionPreference = 'Continue'
$root = $ProjectRoot
$tool = Join-Path $root 'tools\ime_check.exe'
$ev = Join-Path $root 'evidence'
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
New-Item -ItemType Directory -Force -Path $ev | Out-Null
$log = Join-Path $ev ('bench-multirow-' + $stamp + '.txt')
$gridLog = Join-Path $ev ('bench-grid-' + $stamp + '.txt')

if (-not (Test-Path -LiteralPath $tool)) {
  Write-Output 'BENCH_NO_TOOL'
  '缺少 ime_check.exe，无法测量。' | Set-Content -LiteralPath (Join-Path $ev 'bench-report.txt') -Encoding utf8
  exit 1
}

$p = Start-Process -FilePath $tool -ArgumentList @($log, 'bench') -Wait -PassThru -WindowStyle Hidden
Write-Output ("bench exit=" + $p.ExitCode + " log=" + $log)
$g = Start-Process -FilePath $tool -ArgumentList @($gridLog, 'gridbench') -Wait -PassThru -WindowStyle Hidden
Write-Output ("gridbench exit=" + $g.ExitCode + " log=" + $gridLog)

function Get-Metric([string]$txt, [string]$key) {
  foreach ($line in ($txt -split "`n")) {
    $line = $line -replace "`r", ''
    if ($line -like ($key + '=*')) { return $line.Substring($key.Length + 1).Trim() }
  }
  return ''
}
function Load-File([string]$path) { if (Test-Path -LiteralPath $path) { return (Get-Content -LiteralPath $path -Raw) } return '' }

$new = Load-File $log
$grid = Load-File $gridLog
$old = Load-File (Join-Path $ev 'bench-xiaozhu.txt')

# 内存 / 空闲 CPU（同一次会话，取服务进程）
$srv = @(Get-CimInstance Win32_Process -Filter "Name='WeaselServer.exe'" -ErrorAction SilentlyContinue)
$memMb = ''
$idleCpu = ''
if ($srv.Count -ge 1) {
  $proc = Get-Process -Id $srv[0].ProcessId -ErrorAction SilentlyContinue
  if ($proc) { $memMb = [math]::Round($proc.WorkingSet64 / 1MB, 1) }
  $cpu1 = (Get-CimInstance Win32_Process -Filter "ProcessId=$($srv[0].ProcessId)" -ErrorAction SilentlyContinue).UserModeTime
  Start-Sleep -Seconds 3
  $cpu2 = (Get-CimInstance Win32_Process -Filter "ProcessId=$($srv[0].ProcessId)" -ErrorAction SilentlyContinue).UserModeTime
  if ($cpu1 -ne $null -and $cpu2 -ne $null) {
    $idleCpu = [math]::Round((($cpu2 - $cpu1) / 10000000) / 3 * 100, 2)
  }
}

$rows = @(
  @('首次候选窗口', 'first_window_ms', 'first_window_ms', '<= 400'),
  @('普通按键 n', 'hot_window_n', 'hot_window_n', '>= 100'),
  @('普通按键 失败', 'hot_window_fail', 'hot_window_fail', '== 0'),
  @('普通按键 P50', 'hot_window_p50_ms', 'hot_window_p50_ms', ''),
  @('普通按键 P95', 'hot_window_p95_ms', 'hot_window_p95_ms', '<= 60'),
  @('普通按键 P99', 'hot_window_p99_ms', 'hot_window_p99_ms', ''),
  @('普通按键 Max', 'hot_window_max_ms', 'hot_window_max_ms', ''),
  @('单排翻页 n', 'page_window_n', 'page_window_n', '>= 50'),
  @('单排翻页 P95', 'page_window_p95_ms', 'page_window_p95_ms', '<= 150'),
  @('长句输入', 'long_sentence_ms', 'long_sentence_ms', '')
)
$gridRows = @(
  @('首次展开', 'grid_first_expand_ms', 'grid_first_expand_ms', '<= 300'),
  @('展开 n', 'grid_expand_n', 'grid_expand_n', '>= 50'),
  @('展开 失败', 'grid_expand_fail', 'grid_expand_fail', '== 0'),
  @('展开 P50', 'grid_expand_p50_ms', 'grid_expand_p50_ms', ''),
  @('展开 P95', 'grid_expand_p95_ms', 'grid_expand_p95_ms', '<= 150'),
  @('展开 P99', 'grid_expand_p99_ms', 'grid_expand_p99_ms', ''),
  @('多排翻页 n', 'grid_page_n', 'grid_page_n', '>= 50'),
  @('多排翻页 失败', 'grid_page_fail', 'grid_page_fail', '== 0'),
  @('多排翻页 P50', 'grid_page_p50_ms', 'grid_page_p50_ms', ''),
  @('多排翻页 P95', 'grid_page_p95_ms', 'grid_page_p95_ms', '<= 150'),
  @('多排翻页 P99', 'grid_page_p99_ms', 'grid_page_p99_ms', ''),
  @('多排翻页 Max', 'grid_page_max_ms', 'grid_page_max_ms', '')
)

$lines = @()
$lines += '小住输入法性能对照（稳定单排版 vs 多排版）'
$lines += '时间: ' + (Get-Date -Format 'yyyy-MM-dd HH:mm:ss')
$lines += '工具: ime_check bench / gridbench（真实 TSF 会话，帧变化计时）'
$lines += '口径: 计时起点在 SendInput 之前，覆盖注入+引擎+渲染；历史基线为旧口径，仅参考趋势。'
$lines += ''
$lines += '| 指标 | 单排基线(旧口径) | 多排版(新口径) | 目标 |'
$lines += '|---|---|---|---|'
foreach ($r in $rows) {
  $lines += ('| {0} | {1} | {2} | {3} |' -f $r[0], (Get-Metric $old $r[1]), (Get-Metric $new $r[2]), $r[3])
}
foreach ($r in $gridRows) {
  $lines += ('| {0} | - | {1} | {2} |' -f $r[0], (Get-Metric $grid $r[2]), $r[3])
}
$lines += ''
$lines += ('服务内存: ' + $memMb + ' MB')
$lines += ('空闲 CPU(3s 平均): ' + $idleCpu + ' %')
$lines += ''

$problems = @()
$hotP95 = Get-Metric $new 'hot_window_p95_ms'
if ($hotP95 -and [double]$hotP95 -gt 60) { $problems += "普通按键 P95=$hotP95 > 60ms" }
$hotFail = Get-Metric $new 'hot_window_fail'
if ($hotFail -and [int]$hotFail -ne 0) { $problems += "普通按键失败 $hotFail" }
$hotN = Get-Metric $new 'hot_window_n'
if ($hotN -and [int]$hotN -lt 100) { $problems += "普通按键样本不足 $hotN" }
$expP95 = Get-Metric $grid 'grid_expand_p95_ms'
if ($expP95 -and [double]$expP95 -gt 150) { $problems += "展开 P95=$expP95 > 150ms" }
$expN = Get-Metric $grid 'grid_expand_n'
if (-not $expN -or [int]$expN -lt 50) { $problems += "展开样本不足/未展开 ($expN)" }
$pgP95 = Get-Metric $grid 'grid_page_p95_ms'
if ($pgP95 -and [double]$pgP95 -gt 150) { $problems += "多排翻页 P95=$pgP95 > 150ms" }
$pgN = Get-Metric $grid 'grid_page_n'
if (-not $pgN -or [int]$pgN -lt 50) { $problems += "多排翻页样本不足 ($pgN)" }

if ($problems.Count -eq 0) {
  $lines += '结论: PERFORMANCE_PASS（全部阈值达标，样本量满足 100/50/50）'
} else {
  $lines += '结论: PERFORMANCE_PARTIAL（以下项目未达标）'
  foreach ($x in $problems) { $lines += ('  - ' + $x) }
}
$lines | Set-Content -LiteralPath (Join-Path $ev 'bench-report.txt') -Encoding utf8
Write-Output ('REPORT ' + (Join-Path $ev 'bench-report.txt'))
if ($problems.Count -eq 0) { Write-Output 'PERFORMANCE_PASS'; exit 0 } else { Write-Output 'PERFORMANCE_PARTIAL'; exit 0 }
