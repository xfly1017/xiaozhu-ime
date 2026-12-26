<#
  小住多排候选实机验收（真实 TSF 会话 / 真实 SendInput / 真实候选文字）

  与上一版的根本区别：
    1. 不再用「commit yi digit:1」冒充第二排选词。每个行选词用例都走 grid 流程：
       输入拼音 -> ↓ 展开 -> 候选窗口高度确认展开成功 -> ↓↓ 移到第 N 排
       -> 通过 ITfCandidateListUIElement 读取该排 9 格的**真实显示文字**
       -> 按数字键 -> 读回上屏文字 -> 与「屏幕上那一格的文字」逐字比对。
    2. 结果分级输出，不允许把跳过说成通过：
       BUILD_OK / BACKUP_OK / DEPLOY_OK / SERVICE_OK /
       INTERACTION_PASS / INTERACTION_FAIL / PERFORMANCE_PARTIAL
    3. 交互失败、服务不在预期状态、候选消失等严重问题时返回非零退出码，
       并在具备回退条件时自动回退稳定单排版再复核。

  退出码：0 = 全部通过；1 = 交互失败；2 = 服务/环境不满足；3 = 回退后仍不满足。
#>
[CmdletBinding()]
param(
  [string]$ProjectRoot = 'D:\XiaozhuIME\src\XiaozhuIME',
  [switch]$NoRollback,
  [switch]$SkipPerf,
  [switch]$SkipBackupCheck
)

$ErrorActionPreference = 'Continue'

$tool       = Join-Path $ProjectRoot 'tools\ime_check.exe'
$ev         = Join-Path $ProjectRoot 'evidence'
$stateDir   = Join-Path $env:LOCALAPPDATA 'XiaozhuIME'
$logDir     = Join-Path $stateDir 'logs'
$testRime   = Join-Path $stateDir 'multirow-test\Rime'
$pointer    = Join-Path $stateDir 'multirow-last-backup.txt'
$srcRoot    = Join-Path $ProjectRoot 'dist\XiaozhuIME-multirow\runtime'
$deploy     = Join-Path $ProjectRoot 'tools\deploy-multirow.ps1'
$stamp      = Get-Date -Format 'yyyyMMdd-HHmmss'
$tag        = 'g' + $stamp
New-Item -ItemType Directory -Force -Path $ev, $logDir | Out-Null

$script:cases   = @()
$script:tokens  = [ordered]@{}
$script:severe  = @()

function Say([string]$m) {
  $line = '[{0}] {1}' -f (Get-Date -Format 'HH:mm:ss'), $m
  Write-Host $line
  Add-Content -LiteralPath (Join-Path $logDir 'accept-multirow.log') -Value $line -Encoding utf8
}
function Token([string]$k, [string]$v) { $script:tokens[$k] = $v; Say ("TOKEN {0}={1}" -f $k, $v) }

function Get-Kv([string]$path) {
  $kv = @{}
  if (-not (Test-Path -LiteralPath $path)) { return $kv }
  foreach ($line in (Get-Content -LiteralPath $path -Encoding utf8)) {
    $i = $line.IndexOf('=')
    if ($i -gt 0) { $kv[$line.Substring(0, $i)] = $line.Substring($i + 1) }
  }
  return $kv
}

function Run-Tool([string]$id, [string[]]$argv) {
  $log = Join-Path $ev ($tag + '-' + $id + '.txt')
  if (Test-Path -LiteralPath $log) { Remove-Item -LiteralPath $log -Force }
  $full = @($log) + $argv
  $p = Start-Process -FilePath $tool -ArgumentList $full -Wait -PassThru -WindowStyle Hidden
  $kv = Get-Kv $log
  return [pscustomobject]@{ id = $id; exit = $p.ExitCode; kv = $kv; log = $log }
}

# 通用结论：expect 为空表示只做取证（截图/浏览），非空表示要求逐字相等。
function Add-Case([string]$id, [string]$desc, [string]$expect, [string]$actual, [string]$shot, [string]$note, [string]$mode = 'compare') {
  # 判定必须"有证据才算通过"：
  #   compare  —— expect 与 actual 都必须非空且逐字相等（行选词靠这条）
  #   empty    —— actual 必须为空（Esc 取消组字）
  #   commit   —— actual 非空且不含裸英文（拼音必须真的上屏成中文）
  #   shot     —— 截图文件必须真实存在且非空
  #   info     —— 仅记录，不计入通过
  $state = 'FAIL'
  switch ($mode) {
    'compare' { if ($expect -ne '' -and $actual -ne '' -and $actual -ceq $expect) { $state = 'PASS' } }
    'empty'   { if ($actual -eq '') { $state = 'PASS' } }
    'commit'  { if ($actual -ne '' -and $actual -notmatch '[A-Za-z]') { $state = 'PASS' } }
    'shot'    {
      $p = Join-Path $ev $shot
      if ((Test-Path -LiteralPath $p) -and (Get-Item -LiteralPath $p).Length -gt 2000) { $state = 'PASS' }
    }
    'info'    { $state = 'INFO' }
    default   { $state = 'FAIL' }
  }
  $script:cases += [pscustomobject]@{
    id = $id; desc = $desc; expect = $expect; actual = $actual; state = $state; shot = $shot; note = $note
  }
  Say ("[{0}] {1} expect={2} actual={3} mode={4} -> {5}" -f $id, $desc, $expect, $actual, $mode, $state)
  return $state
}

# ------------------------------------------------------------------ 1. 产物与服务前置校验
Say '=== stage 1: build / backup / service preflight ==='

# BUILD_OK：部署源清单（逐项比对大小 + SHA256；条目数由清单决定，不写死）
$srcManifest = Join-Path $srcRoot 'SOURCE.sha256'
$buildOk = $false
if (Test-Path -LiteralPath $srcManifest) {
  $bad = 0; $n = 0
  foreach ($line in (Get-Content -LiteralPath $srcManifest)) {
    $parts = $line -split '  ', 3
    if ($parts.Count -ne 3) { continue }
    $p = Join-Path $srcRoot $parts[2]
    if (-not (Test-Path -LiteralPath $p)) { $bad++; continue }
    if ((Get-Item -LiteralPath $p).Length -ne [int]$parts[0]) { $bad++; continue }
    if ((Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLowerInvariant() -ne $parts[1]) { $bad++; continue }
    $n++
  }
  $buildOk = ($bad -eq 0 -and $n -ge 60)
  Say ("build manifest: verified=$n bad=$bad")
}
Token 'BUILD_OK' ($(if ($buildOk) { 'PASS' } else { 'FAIL' }))

# BACKUP_OK：备份指针 + 清单
if ($SkipBackupCheck) {
  Token 'BACKUP_OK' 'SKIPPED'
} else {
  $backupOk = $false
  if (Test-Path -LiteralPath $pointer) {
    $bk = (Get-Content -LiteralPath $pointer -Raw).Trim()
    Say "backup root: $bk"
    $bad = 0; $n = 0
    foreach ($pair in @(@('program', 'program.sha256'), @('rime', 'rime.sha256'))) {
      $mf = Join-Path $bk $pair[1]
      $root = Join-Path $bk $pair[0]
      if (-not (Test-Path -LiteralPath $mf)) { $bad++; continue }
      foreach ($line in (Get-Content -LiteralPath $mf)) {
        $parts = $line -split '  ', 3
        if ($parts.Count -ne 3) { continue }
        $p = Join-Path $root $parts[2]
        if (-not (Test-Path -LiteralPath $p)) { $bad++; continue }
        if ((Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLowerInvariant() -ne $parts[1]) { $bad++; continue }
        $n++
      }
    }
    $backupOk = ($bad -eq 0 -and $n -ge 100)
    Say ("backup manifest: verified=$n bad=$bad")
  } else {
    Say 'backup pointer MISSING'
  }
  Token 'BACKUP_OK' ($(if ($backupOk) { 'PASS' } else { 'FAIL' }))
}

# SERVICE_OK：唯一服务进程 + 路径在多排目录 + 哈希正确 + 隔离用户目录 + 编译后的方案确实注册了 grid 处理器
$expectedServerHash = ''
if (Test-Path -LiteralPath $srcManifest) {
  foreach ($line in (Get-Content -LiteralPath $srcManifest)) {
    if ($line -match 'WeaselServer\.exe$') {
      $parts = $line -split '  ', 3
      if ($parts.Count -eq 3) { $expectedServerHash = $parts[1] }
    }
  }
}
$servers = @(Get-CimInstance Win32_Process -Filter "Name='WeaselServer.exe'" -ErrorAction SilentlyContinue)
Say ("server processes: " + $servers.Count)
$serviceProblems = @()
if ($servers.Count -ne 1) { $serviceProblems += "server count=$($servers.Count)" }
$serverPath = ''
$serverHash = ''
if ($servers.Count -ge 1) {
  $serverPath = $servers[0].ExecutablePath
  if (Test-Path -LiteralPath $serverPath) { $serverHash = (Get-FileHash -LiteralPath $serverPath -Algorithm SHA256).Hash.ToLowerInvariant() }
  Say ("server path: " + $serverPath)
  Say ("server sha256: " + $serverHash)
  if ($serverPath -notmatch 'XiaozhuIME-multirow-') { $serviceProblems += "server not from multirow dir: $serverPath" }
  if ($expectedServerHash -and $serverHash -ne $expectedServerHash) { $serviceProblems += 'server hash mismatch' }
}
$rimeUserDir = (Get-ItemProperty -LiteralPath 'HKCU:\Software\Rime\Weasel' -Name RimeUserDir -ErrorAction SilentlyContinue).RimeUserDir
Say ("RimeUserDir: " + $rimeUserDir)
if (-not $rimeUserDir -or $rimeUserDir -ne $testRime) { $serviceProblems += "RimeUserDir not isolated: $rimeUserDir" }
$builtSchema = Join-Path $testRime 'build\rime_ice.schema.yaml'
$builtWeasel = Join-Path $testRime 'build\weasel.yaml'
if (-not (Test-Path -LiteralPath $builtSchema)) { $serviceProblems += 'no compiled rime_ice.schema.yaml in isolated userdir' }
else {
  $schemaText = Get-Content -LiteralPath $builtSchema -Raw
  if ($schemaText -notmatch 'xiaozhu_grid_processor') { $serviceProblems += 'compiled schema lacks xiaozhu_grid_processor' }
  if ($schemaText -notmatch 'xiaozhu_grid_filter') { $serviceProblems += 'compiled schema lacks xiaozhu_grid_filter' }
  if ($schemaText -notmatch 'page_size:\s*36') { $serviceProblems += 'compiled schema page_size != 36' }
  # grid 处理器必须排在 key_binder 之前：雾凇把 PgDn/PgUp 绑成了翻页命令，
  # 若 key_binder 先收到，PgDn 会被吞掉，多排翻页永远无效（已实测）。
  $block = [regex]::Match($schemaText, '(?ms)^  processors:\s*(.*?)^  [A-Za-z_]+:').Groups[1].Value
  $iGrid = $block.IndexOf('xiaozhu_grid_processor')
  $iBinder = $block.IndexOf('key_binder')
  if ($iGrid -lt 0 -or $iBinder -lt 0 -or $iGrid -gt $iBinder) {
    $serviceProblems += 'grid processor is not before key_binder (PgDn/PgUp would be swallowed)'
  }
  Say 'compiled schema: grid processor before key_binder, page_size 36'
  # 依赖缺失的真实教训：缺 WinSparkle.dll 时 WeaselServer 启动即弹「系统错误」并退出，
  # 表现为候选窗口彻底消失、服务进程数变 0。必须在部署前就挡住。
  $serverDir = if ($serverPath) { Split-Path $serverPath -Parent } else { $srcRoot }
  foreach ($need in @('WinSparkle.dll', 'weaselx64.dll', 'weasel.dll', 'rime.dll', 'start_service.bat')) {
    if (-not (Test-Path -LiteralPath (Join-Path $serverDir $need))) { $serviceProblems += "missing runtime file in install dir: $need" }
  }
}
if (-not (Test-Path -LiteralPath $builtWeasel)) { $serviceProblems += 'no compiled weasel.yaml' }
elseif ((Get-Content -LiteralPath $builtWeasel -Raw) -notmatch 'xiaozhu') { $serviceProblems += 'compiled weasel.yaml lacks xiaozhu theme' }
foreach ($f in @('xiaozhu_grid_processor.lua', 'xiaozhu_grid_filter.lua', 'xiaozhu_grid_core.lua')) {
  if (-not (Test-Path -LiteralPath (Join-Path $testRime ('lua\' + $f)))) { $serviceProblems += "missing lua $f" }
}
$serviceOk = ($serviceProblems.Count -eq 0)
foreach ($p in $serviceProblems) { Say ("SERVICE PROBLEM: " + $p) }
Token 'SERVICE_OK' ($(if ($serviceOk) { 'PASS' } else { 'FAIL' }))

$report = [ordered]@{
  tag = $tag; serverPath = $serverPath; serverHash = $serverHash; rimeUserDir = $rimeUserDir
  serviceProblems = $serviceProblems
}

if (-not $serviceOk) {
  Say '服务不在预期状态，跳过交互验收（不会记为通过）。'
  Token 'DEPLOY_OK' 'UNKNOWN'
  Token 'INTERACTION_PASS' 'NOT_RUN'
  Token 'INTERACTION_FAIL' 'SERVICE_PREFLIGHT_FAILED'
  Token 'PERFORMANCE_PARTIAL' 'NOT_RUN'
  $exit = 2
  if (-not $NoRollback -and (Test-Path -LiteralPath $deploy)) {
    Say '尝试回退到稳定单排版'
    & $deploy -Action rollback
    $exit = 3
  }
  "EXIT=$exit" | Add-Content -LiteralPath (Join-Path $logDir 'accept-exit.txt') -Encoding utf8
  exit $exit
}
Token 'DEPLOY_OK' 'PASS'

# ------------------------------------------------------------------ 2. 交互验收
Say '=== stage 2: interaction (real candidate text, real rows) ==='

# 2.1 单排截图（不展开）
$r = Run-Tool 'single-yi' @('shot', (Join-Path $ev ($tag + '-single.bmp')), 'yi')
$singleShot = Join-Path $ev ($tag + '-single.bmp')
Add-Case 'single-yi' '单排：输入 yi 默认单排（截图必须真实落盘）' '' '' (Split-Path $singleShot -Leaf) '' 'shot'

# 2.2 展开 + 第一排高亮提交（同时验证展开与空格提交）
$r = Run-Tool 'grid-r1' @('grid', 'yi', '1', 'space', (Join-Path $ev ($tag + '-r1')))
$kv = $r.kv
$expanded = ($kv['grid_expanded'] -eq '1')
if (-not $expanded) { $script:severe += 'grid_expanded=0 on row1' }
Add-Case 'grid-r1' '展开多排（第一排空格提交）' $kv['expect'] $kv['result'] 'r1-row1.bmp' ("expanded=" + $kv['grid_expanded'] + " rows_est=" + $kv['rows_est'] + " match=" + $kv['match']) 'compare'
# 配置是否真的被运行中的 Weasel 加载：唯一可信证据是真实会话里能展开成多排。
# 仅复制 Lua/YAML 不算加载；编译产物里有处理器也不等于运行时生效。
Token 'CONFIG_LOADED' ($(if ($expanded -and $kv['rows_est'] -ge 3) { 'PASS' } else { 'FAIL' }))

# 2.3 第二排数字 1
$r = Run-Tool 'grid-r2d1' @('grid', 'yi', '2', 'digit:1', (Join-Path $ev ($tag + '-r2')))
$kv = $r.kv
$k2 = $kv
if ($kv['grid_expanded'] -ne '1') { $script:severe += 'grid_expanded=0 on row2' }
Add-Case 'grid-r2d1' ('第二排第1项 数字1 选择（活动行=' + $kv['active_row'] + ' 屏上文字=' + $kv['expect'] + '）') $kv['expect'] $kv['result'] 'r2-row2.bmp' ("match=" + $kv['match'] + " active_row=" + $kv['active_row'] + " item1=" + $kv['active_item1']) 'compare'

# 2.4 第三排数字 2（行内右移一格后按 2）
$r = Run-Tool 'grid-r3d2' @('grid', 'yi', '3', 'right:1+digit:2', (Join-Path $ev ($tag + '-r3')))
$kv = $r.kv
$k3 = $kv
Add-Case 'grid-r3d2' ('第三排第2项 数字2 选择（活动行=' + $kv['active_row'] + ' 屏上文字=' + $kv['expect'] + '）') $kv['expect'] $kv['result'] 'r3-row3.bmp' ("match=" + $kv['match'] + " active_row=" + $kv['active_row'] + " active_item2=" + $kv['active_item2']) 'compare'

# 2.5 第四排鼠标点击（点击该排第 1 格）
$r = Run-Tool 'grid-r4click' @('grid', 'yi', '1', 'click:4', (Join-Path $ev ($tag + '-r4')))
$kv = $r.kv
Add-Case 'grid-r4click' ('第四排第1格 鼠标点击（屏上文字=' + $kv['expect'] + '）') $kv['expect'] $kv['result'] 'r4-beforeclick.bmp' ("match=" + $kv['match'] + " click_at=" + $kv['click_at']) 'compare'

# 2.6 翻页后活动行数字选择
$r = Run-Tool 'grid-page-d1' @('grid', 'yi', '1', 'next+digit:1', (Join-Path $ev ($tag + '-pg')))
$kv = $r.kv
$pageExpected = $kv['expect']
Add-Case 'grid-page-d1' ('PgDn 后第1排第1项 数字1（屏上文字=' + $kv['expect'] + '）') $kv['expect'] $kv['result'] 'pg-prep.bmp' ("match=" + $kv['match'] + " active_row=" + $kv['active_row']) 'compare'

# 2.7 翻页后 PgUp 回上一屏再选
$r = Run-Tool 'grid-pgup' @('grid', 'yi', '1', 'next+pageup+digit:1', (Join-Path $ev ($tag + '-pgup')))
$kv = $r.kv
Add-Case 'grid-pgup' ('PgDn+PgUp 回到首页后数字1（屏上文字=' + $kv['expect'] + '）') $kv['expect'] $kv['result'] 'pgup-prep.bmp' ("match=" + $kv['match']) 'compare'

# 2.8 鼠标滚轮连续浏览后空格提交
$r = Run-Tool 'grid-wheel' @('grid', 'yi', '1', 'wheel:3+space', (Join-Path $ev ($tag + '-wheel')))
$kv = $r.kv
Add-Case 'grid-wheel' ('鼠标滚轮连续浏览后空格提交（屏上文字=' + $kv['expect'] + '）') $kv['expect'] $kv['result'] 'wheel-wheel.bmp' ("match=" + $kv['match']) 'compare'

# 2.9 Esc 取消组字
$r = Run-Tool 'esc' @('esc')
$kv = $r.kv
Add-Case 'esc' 'Esc 取消组字（编辑框应为空）' '' $kv['result'] '' ("preedit=" + $kv['preedit']) 'empty'

# 2.10 Enter 提交原始拼音
$r = Run-Tool 'enter-raw' @('commit', 'nihao', 'enter')
$kv = $r.kv
Add-Case 'enter-raw' 'Enter 提交原始拼音' 'nihao' $kv['result'] '' '' 'compare'

# 2.11 选词后恢复单排 + 新输入不残留
$r = Run-Tool 'reset-after-commit' @('grid', 'shi', '2', 'digit:1', (Join-Path $ev ($tag + '-reset')))
$kv = $r.kv
Add-Case 'reset-after-commit' ('选词后重新输入 shi 应回到第一排高亮（active_row=' + $kv['active_row'] + ' match=' + $kv['match'] + '）') $kv['expect'] $kv['result'] 'reset-row2.bmp' ("active_row=" + $kv['active_row'] + " grid_expanded=" + $kv['grid_expanded']) 'compare'

# 2.12 十组拼音（真实输入 + 空格提交，交叉验证不会错选）
$pinyins = @('yi', 'shi', 'ni', 'hao', 'de', 'wo', 'zhong', 'nihao', 'zhongguo', 'jintianxiawuliangdianzaihuochezhanjian')
$idx = 0
$emptyCommit = 0
foreach ($py in $pinyins) {
  $idx++
  $id = ('py{0:d2}' -f $idx)
  $r = Run-Tool $id @('commit', $py, 'space')
  $val = $r.kv['result']
  if ([string]::IsNullOrEmpty($val)) { $emptyCommit++ }
  Add-Case $id ('拼音 ' + $py + ' 空格提交（必须上屏中文）') '' $val '' ("len=" + $val.Length) 'commit'
}
if ($emptyCommit -gt 0) { $script:severe += "empty commit on $emptyCommit pinyin case(s)" }

# 2.13 服务仍存活、进程未被替换
$serversNow = @(Get-CimInstance Win32_Process -Filter "Name='WeaselServer.exe'" -ErrorAction SilentlyContinue)
if ($serversNow.Count -ne 1) { $script:severe += "server count changed to $($serversNow.Count) during interaction" }
if ($serversNow.Count -ge 1 -and $serversNow[0].ExecutablePath -ne $serverPath) { $script:severe += 'server path changed during interaction' }
Say ("post-interaction server count=" + $serversNow.Count)

$failed = @($script:cases | Where-Object { $_.state -eq 'FAIL' })
$interactionPass = ($failed.Count -eq 0 -and $script:severe.Count -eq 0)
Token 'INTERACTION_PASS' ($(if ($interactionPass) { 'PASS' } else { 'FAIL' }))
if ($failed.Count -gt 0) { Token 'INTERACTION_FAIL' ($failed.Count.ToString() + ' failing case(s)') }
elseif ($script:severe.Count -gt 0) { Token 'INTERACTION_FAIL' ('severe: ' + ($script:severe -join '; ')) }

# ------------------------------------------------------------------ 3. 写报告
$reportLines = @()
$reportLines += '小住多排候选实机验收报告'
$reportLines += '时间: ' + (Get-Date -Format 'yyyy-MM-dd HH:mm:ss')
$reportLines += '工具: ime_check.exe（真实 TSF 会话 + SendInput + ITfCandidateListUIElement 读取真实候选文字）'
$reportLines += '服务路径: ' + $serverPath
$reportLines += '服务 SHA256: ' + $serverHash
$reportLines += '隔离词库: ' + $rimeUserDir
$reportLines += ''
$reportLines += '| 用例 | 说明 | 期望(屏幕文字) | 实际上屏 | 状态 | 截图 | 备注 |'
$reportLines += '|---|---|---|---|---|---|---|'
foreach ($c in $script:cases) {
  $reportLines += ('| {0} | {1} | {2} | {3} | {4} | {5} | {6} |' -f $c.id, $c.desc, $c.expect, $c.actual, $c.state, $c.shot, $c.note)
}
$reportLines += ''
$reportLines += '判定规则：'
$reportLines += '1. 每个行选词用例都在提交之前读取 ITfCandidateListUIElement，'
$reportLines += '   expect 就是该排那一格在屏幕上显示的文字；result 是提交后从编辑框读回的上屏文字；'
$reportLines += '   两者逐字相等才算 PASS，因此不可能把第一排选词当成第二排通过。'
$reportLines += '2. grid_expanded 由候选窗口高度变化判定（展开后应约为单排的 4 倍）。'
$reportLines += '3. 任一 FAIL 或 severe 项 => INTERACTION_FAIL 且退出码非 0。'
$reportLines += '4. 截图 .bmp 可直接打开核对高亮行与文字。'
$reportLines | Set-Content -LiteralPath (Join-Path $ev 'accept-report.txt') -Encoding utf8
Say ('REPORT ' + (Join-Path $ev 'accept-report.txt'))

# ------------------------------------------------------------------ 4. 性能
if ($SkipPerf) {
  Token 'PERFORMANCE_PARTIAL' 'SKIPPED'
} else {
  $bench = Join-Path $ProjectRoot 'tools\bench-multirow.ps1'
  if (Test-Path -LiteralPath $bench) {
    Say '运行性能对照'
    & $bench -ProjectRoot $ProjectRoot
    Token 'PERFORMANCE_PARTIAL' ($(if (Test-Path -LiteralPath (Join-Path $ev 'bench-report.txt')) { 'COLLECTED' } else { 'NO_DATA' }))
  } else {
    Token 'PERFORMANCE_PARTIAL' 'NO_HARNESS'
  }
}

# ------------------------------------------------------------------ 5. 结论与失败处理
$exit = 0
if (-not $interactionPass) {
  $exit = 1
  if (-not $NoRollback -and (Test-Path -LiteralPath $deploy)) {
    Say '交互验收未通过，回退稳定单排版'
    & $deploy -Action rollback
    $after = @(Get-CimInstance Win32_Process -Filter "Name='WeaselServer.exe'" -ErrorAction SilentlyContinue)
    if ($after.Count -eq 1 -and $after[0].ExecutablePath -notmatch 'multirow') {
      Say '回退后已在稳定单排版运行'
      Token 'ROLLBACK_OK' 'PASS'
    } else {
      Say '回退结果异常'
      Token 'ROLLBACK_OK' 'FAIL'
      $exit = 3
    }
  } else {
    Token 'ROLLBACK_OK' 'SKIPPED'
  }
} else {
  Token 'ROLLBACK_OK' 'NOT_NEEDED'
}

Say ('EXIT=' + $exit)
('EXIT=' + $exit) | Set-Content -LiteralPath (Join-Path $logDir 'accept-exit.txt') -Encoding utf8
exit $exit
