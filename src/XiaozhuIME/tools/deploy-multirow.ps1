<#
  XiaozhuIME multirow deployment helper (pure ASCII, PowerShell 5.1 safe).

  Layout / safety rules
  ---------------------
  * Stable single-row build keeps running from C:\Program Files\XiaozhuIME.
    It is never overwritten or deleted by this script.
  * Multirow build is installed into an independent version directory
    C:\Program Files\XiaozhuIME-multirow-<tag>; switching is done by
    re-registering CLSID / Run / WeaselRoot and restarting the server, so a
    failed copy can never leave the machine without a working IME.
  * Personal dictionary isolation uses the official Weasel mechanism
    HKCU\Software\Rime\Weasel\RimeUserDir (same value WeaselSetup.exe
    /userdir writes). Production %APPDATA%\Rime is never written.
  * Privilege split: ONLY the machine stage (Program Files + HKLM) elevates.
    User config, the isolated user dir, the server start and all interaction
    tests run in the normal (non-elevated) user session.

  Status tokens printed on stdout (never claim more than actually done)
    BUILD_OK / BACKUP_OK / DEPLOY_OK / SERVICE_OK / CONFIG_OK

  Exit codes: 0 success, 1 failure (auto rollback attempted), 2 elevation
  refused, 3 rollback failed.

  Actions
    backup    consistent snapshot of Program Files\XiaozhuIME + %APPDATA%\Rime
    deploy    machine stage (elevated) + user stage + compile + start + verify
    rollback  restore stable single-row build and start it
    verify    report current live state only (no changes)
#>
[CmdletBinding()]
param(
  [Parameter(Mandatory=$true)][ValidateSet('backup','deploy','user','rollback','verify')][string]$Action,
  [string]$SourceRoot = 'D:\XiaozhuIME\src\XiaozhuIME\dist\XiaozhuIME-multirow\runtime',
  [string]$ProjectRoot = 'D:\XiaozhuIME\src\XiaozhuIME',
  [string]$VersionTag = '',
  [switch]$Machine,
  [switch]$NoSessionProbe
)
$ErrorActionPreference = 'Stop'

$StableDir  = Join-Path $env:ProgramFiles 'XiaozhuIME'
$RimeDir    = Join-Path $env:APPDATA 'Rime'
$StateDir   = Join-Path $env:LOCALAPPDATA 'XiaozhuIME'
$BackupRoot = Join-Path $StateDir 'multirow-backup'
$Pointer    = Join-Path $StateDir 'multirow-last-backup.txt'
$TestRime   = Join-Path $StateDir 'multirow-test\Rime'
$LogDir     = Join-Path $StateDir 'logs'
$StageDir   = Join-Path $StateDir 'multirow-stage'
$ActiveFile = Join-Path $StateDir 'multirow-active-dir.txt'
New-Item -ItemType Directory -Force -Path $StateDir, $LogDir, $BackupRoot | Out-Null
$Log = Join-Path $LogDir 'deploy-multirow.log'

$Clsid = '{A3F4CDED-B1E9-41EE-9CA6-7B4D0DE6CB0A}'
$UserKey = 'HKCU:\Software\Rime\Weasel'
if (-not $VersionTag) { $VersionTag = Get-Date -Format 'yyyyMMdd-HHmmss' }
$MultiDir = Join-Path $env:ProgramFiles ('XiaozhuIME-multirow-' + $VersionTag)

function Say([string]$m) {
  $line = '[{0}] {1}' -f (Get-Date -Format 'HH:mm:ss'), $m
  Write-Host $line
  Add-Content -LiteralPath $Log -Value $line -Encoding utf8
}
function Fail([string]$m) { Say "FAIL: $m"; throw $m }
function Sha([string]$p) { return (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLowerInvariant() }
function ServerProcs {
  # 逗号防止 PowerShell 把单元素数组展开成标量，调用方才能安全使用 .Count
  $list = @(Get-CimInstance Win32_Process -Filter "Name='WeaselServer.exe'" -ErrorAction SilentlyContinue)
  return ,$list
}
function Test-Admin {
  $id = [Security.Principal.WindowsIdentity]::GetCurrent()
  $principal = New-Object Security.Principal.WindowsPrincipal($id)
  return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Stop-Server {
  $procs = ServerProcs
  if ($procs.Count -eq 0) { Say 'no server running'; return }
  foreach ($p in $procs) {
    Say ("stopping WeaselServer " + $p.ProcessId + " " + $p.ExecutablePath)
    Stop-Process -Id $p.ProcessId -Force -ErrorAction SilentlyContinue
  }
  $deadline = (Get-Date).AddSeconds(15)
  while ((ServerProcs).Count -gt 0 -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 200 }
  if ((ServerProcs).Count -gt 0) { Fail 'WeaselServer still running after stop' }
  Say 'server stopped'
}

# Start the server at the interactive user's integrity level. If this process
# is elevated, ask the shell to launch it so the IME is NOT running as admin.
function Start-Server([string]$dir) {
  $exe = Join-Path $dir 'WeaselServer.exe'
  if (-not (Test-Path -LiteralPath $exe)) { Fail "no WeaselServer at $exe" }
  $existing = ServerProcs
  if ($existing.Count -gt 0) {
    if ($existing[0].ExecutablePath -eq $exe) { Say ('server already running from ' + $exe); return }
    Fail ('another server is running: ' + $existing[0].ExecutablePath)
  }
  if (Test-Admin) {
    try {
      $shell = New-Object -ComObject Shell.Application
      $shell.ShellExecute($exe, '', $dir, 'open', 1) | Out-Null
      Say 'server launch delegated to interactive shell (not elevated)'
    } catch {
      Say ('shell start failed, falling back to Start-Process: ' + $_.Exception.Message)
      Start-Process -FilePath $exe -WorkingDirectory $dir | Out-Null
    }
  } else {
    Start-Process -FilePath $exe -WorkingDirectory $dir | Out-Null
  }
  $deadline = (Get-Date).AddSeconds(20)
  while ((Get-Date) -lt $deadline) {
    if ((ServerProcs).Count -gt 0) { break }
    Start-Sleep -Milliseconds 250
  }
  $procs = ServerProcs
  if ($procs.Count -eq 0) { Fail 'WeaselServer did not start' }
  # 必须确认它「活着」而不是一闪而过：上一轮多排服务出现过启动后立刻退出的情况，
  # 只看"曾经出现过进程"会把假启动当成功。
  $upPid = $procs[0].ProcessId
  Start-Sleep -Milliseconds 1500
  $still = @(ServerProcs | Where-Object { $_.ProcessId -eq $upPid })
  if ($still.Count -eq 0) { Fail ('WeaselServer exited right after start (pid=' + $upPid + ')') }
  Say ('server started pid=' + $procs[0].ProcessId + ' path=' + $procs[0].ExecutablePath + ' (alive after 1.5s)')
}
function Robo([string]$src, [string]$dst) {
  if (-not (Test-Path -LiteralPath $src)) { Fail "robocopy source missing: $src" }
  New-Item -ItemType Directory -Force -Path $dst | Out-Null
  & robocopy $src $dst /E /R:1 /W:1 /NFL /NDL /NP /XJ | Out-Null
  if ($LASTEXITCODE -ge 8) { Fail ("robocopy failed ($LASTEXITCODE): $src -> $dst") }
}
function Write-Manifest([string]$root, [string]$out) {
  $lines = @()
  Get-ChildItem -LiteralPath $root -Recurse -File -Force | ForEach-Object {
    $rel = $_.FullName.Substring($root.Length).TrimStart('\')
    $lines += ($_.Length.ToString() + '  ' + (Sha $_.FullName) + '  ' + $rel)
  }
  $lines | Set-Content -LiteralPath $out -Encoding utf8
  Say ("manifest: " + $lines.Count + " files -> $out")
}
function Assert-Manifest([string]$root, [string]$manifest) {
  if (-not (Test-Path -LiteralPath $manifest)) { Fail "manifest missing: $manifest" }
  $n = 0
  foreach ($line in (Get-Content -LiteralPath $manifest)) {
    $parts = $line -split '  ', 3
    if ($parts.Count -ne 3) { continue }
    $len = [int]$parts[0]; $hash = $parts[1]; $rel = $parts[2]
    $p = Join-Path $root $rel
    if (-not (Test-Path -LiteralPath $p)) { Fail "manifest item missing: $rel" }
    if ((Get-Item -LiteralPath $p).Length -ne $len) { Fail "manifest size mismatch: $rel" }
    if ((Sha $p) -ne $hash) { Fail "manifest hash mismatch: $rel" }
    $n++
  }
  if ($n -lt 1) { Fail "empty manifest: $manifest" }
  Say ("manifest verified: $n files in $root")
  return $n
}
function Set-RegString([string]$hive, [string]$sub, [string]$name, [string]$value) {
  if ($hive -eq 'HKLM') { $root = [Microsoft.Win32.Registry]::LocalMachine } else { $root = [Microsoft.Win32.Registry]::CurrentUser }
  $key = $root.OpenSubKey($sub, $true)
  if (-not $key) { $key = $root.CreateSubKey($sub, $true) }
  if (-not $key) { Fail "cannot open registry key: $hive\$sub" }
  $key.SetValue($name, $value, [Microsoft.Win32.RegistryValueKind]::String)
  $key.Close()
}
function Remove-HkcuOverride([string]$guid) {
  foreach ($p in @("HKCU:\Software\Classes\CLSID\$guid\InprocServer32",
                   "HKCU:\Software\Classes\WOW6432Node\CLSID\$guid\InprocServer32")) {
    if (Test-Path -LiteralPath $p) { Remove-Item -LiteralPath $p -Recurse -Force; Say "removed override $p" }
  }
}
function Set-UserDir([string]$path) {
  if ($path) { Set-RegString 'HKCU' 'Software\Rime\Weasel' 'RimeUserDir' $path }
  else {
    # 注意：Test-Path 对注册表「值路径」不可靠（曾导致回退时清不掉覆盖，
    # 稳定版程序继续读测试词库）。必须用 Remove-ItemProperty 按值名删除。
    Remove-ItemProperty -LiteralPath $UserKey -Name 'RimeUserDir' -ErrorAction SilentlyContinue
  }
  $v = (Get-ItemProperty -LiteralPath $UserKey -Name RimeUserDir -ErrorAction SilentlyContinue).RimeUserDir
  Say "RimeUserDir now: $v"
}
function Register-Build([string]$dir) {
  Say "registering build: $dir"
  $c64 = Join-Path $dir 'weaselx64.dll'
  $c86 = Join-Path $dir 'weasel.dll'
  foreach ($f in @($c64,$c86)) { if (-not (Test-Path -LiteralPath $f)) { Fail "client missing: $f" } }
  Set-RegString 'HKLM' "SOFTWARE\Classes\CLSID\$Clsid\InprocServer32" '' $c64
  Set-RegString 'HKLM' "SOFTWARE\Classes\CLSID\$Clsid\InprocServer32" 'ThreadingModel' 'Apartment'
  Set-RegString 'HKLM' "SOFTWARE\WOW6432Node\Classes\CLSID\$Clsid\InprocServer32" '' $c86
  Set-RegString 'HKLM' "SOFTWARE\WOW6432Node\Classes\CLSID\$Clsid\InprocServer32" 'ThreadingModel' 'Apartment'
  Remove-HkcuOverride $Clsid
  $server = Join-Path $dir 'WeaselServer.exe'
  Set-RegString 'HKLM' 'SOFTWARE\Microsoft\Windows\CurrentVersion\Run' 'WeaselServer' ('"' + $server + '"')
  foreach ($sub in @('SOFTWARE\Rime\Weasel','SOFTWARE\WOW6432Node\Rime\Weasel')) {
    Set-RegString 'HKLM' $sub 'WeaselRoot' $dir
    Set-RegString 'HKLM' $sub 'ServerExecutable' 'WeaselServer.exe'
  }
  Say 'machine registration updated (CLSID 32/64, Run key, WeaselRoot)'
}
function Assert-Backup([string]$root) {
  if (-not (Test-Path -LiteralPath $root)) { Fail "backup root missing: $root" }
  $a = Assert-Manifest (Join-Path $root 'program') (Join-Path $root 'program.sha256')
  $b = Assert-Manifest (Join-Path $root 'rime') (Join-Path $root 'rime.sha256')
  if ($a -lt 50) { Fail "program backup too small: $a" }
  if ($b -lt 50) { Fail "rime backup too small: $b" }
}

# ---- config compilation in the isolated user dir -------------------------
function Invoke-Deployer([string]$dir) {
  $exe = Join-Path $dir 'WeaselDeployer.exe'
  if (-not (Test-Path -LiteralPath $exe)) { Fail "no WeaselDeployer.exe in $dir" }
  $userDir = (Get-ItemProperty -LiteralPath $UserKey -Name RimeUserDir -ErrorAction SilentlyContinue).RimeUserDir
  Say ("running WeaselDeployer /deploy with RimeUserDir=" + $userDir)
  $p = Start-Process -FilePath $exe -ArgumentList '/deploy' -WorkingDirectory $dir -Wait -PassThru
  Say ('deployer exit=' + $p.ExitCode)
  if ($p.ExitCode -ne 0) { Fail ('WeaselDeployer /deploy failed exit=' + $p.ExitCode) }
}
function Assert-CompiledConfig([string]$userDir) {
  $build = Join-Path $userDir 'build'
  if (-not (Test-Path -LiteralPath $build)) { Fail "no build dir in $userDir (config not compiled)" }
  $schema = Join-Path $build 'rime_ice.schema.yaml'
  if (-not (Test-Path -LiteralPath $schema)) { Fail 'compiled rime_ice.schema.yaml missing' }
  $text = Get-Content -LiteralPath $schema -Raw
  if ($text -notmatch 'xiaozhu_grid_processor') { Fail 'compiled schema has no xiaozhu_grid_processor' }
  if ($text -notmatch 'xiaozhu_grid_filter') { Fail 'compiled schema has no xiaozhu_grid_filter' }
  if ($text -notmatch 'page_size:\s*36') { Fail 'compiled schema page_size is not 36' }
  # 顺序断言：grid 处理器必须在 key_binder 之前，否则 PgDn/PgUp 会被雾凇的
  # key_bindings 当成翻页命令吞掉，多排永远翻不到下一页（已实测）。
  $block = [regex]::Match($text, '(?ms)^  processors:\s*(.*?)^  [A-Za-z_]+:').Groups[1].Value
  $iGrid = $block.IndexOf('xiaozhu_grid_processor')
  $iBinder = $block.IndexOf('key_binder')
  if ($iGrid -lt 0 -or $iBinder -lt 0 -or $iGrid -gt $iBinder) { Fail 'compiled schema: grid processor is not before key_binder' }
  Say 'compiled schema: grid processor before key_binder, filter + page_size 36 present'
  $weasel = Join-Path $build 'weasel.yaml'
  if (-not (Test-Path -LiteralPath $weasel)) { Fail 'compiled weasel.yaml missing' }
  if ((Get-Content -LiteralPath $weasel -Raw) -notmatch 'xiaozhu') { Fail 'compiled weasel.yaml has no xiaozhu theme' }
  Say 'compiled weasel.yaml: xiaozhu theme present'
  Write-Output 'CONFIG_OK'
}

function Assert-Live([string]$dir, [string]$expectedHash, [string]$expectedUserDir = '') {
  Say '--- live verification ---'
  $procs = ServerProcs
  if ($procs.Count -ne 1) { Fail ("server count=" + $procs.Count + ", expected exactly 1") }
  $expected = Join-Path $dir 'WeaselServer.exe'
  if ($procs[0].ExecutablePath -ne $expected) { Fail ("server path=" + $procs[0].ExecutablePath + " expected=" + $expected) }
  Say ("live process pid=" + $procs[0].ProcessId + " path=" + $procs[0].ExecutablePath)
  $h = Sha $procs[0].ExecutablePath
  Say ("live SHA256=" + $h)
  if ($expectedHash -and $h -ne $expectedHash) { Fail ("live hash $h != expected $expectedHash") }
  $runVal = (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Run' -Name WeaselServer).WeaselServer
  Say ("Run key=" + $runVal)
  if ($runVal -ne ('"' + $expected + '"')) { Fail 'Run key does not point to active server' }
  $v = (Get-ItemProperty -LiteralPath $UserKey -Name RimeUserDir -ErrorAction SilentlyContinue).RimeUserDir
  Say ("RimeUserDir=" + $v)
  if ($dir -ne $StableDir) {
    if ($v -ne $TestRime) { Fail ("RimeUserDir=$v expected=$TestRime") }
    Assert-CompiledConfig $TestRime | Out-Null
    foreach ($f in @('xiaozhu_grid_processor.lua','xiaozhu_grid_filter.lua','xiaozhu_grid_core.lua')) {
      if (-not (Test-Path -LiteralPath (Join-Path $TestRime ('lua\' + $f)))) { Fail "missing lua: $f" }
    }
    Say 'grid lua present in isolated userdir'
  } else {
    if ($v -ne $expectedUserDir) { Fail ("stable build but RimeUserDir=$v expected=[$expectedUserDir]") }
  }
}
function Invoke-SessionProbe {
  Say '--- session probe (real TSF input) ---'
  $exe = Join-Path $ProjectRoot 'tools\ime_check.exe'
  if (-not (Test-Path -LiteralPath $exe)) { Fail 'ime_check.exe missing; cannot prove a real input session' }
  $log = Join-Path $LogDir 'session-probe.txt'
  if (Test-Path -LiteralPath $log) { Remove-Item -LiteralPath $log -Force }
  $p = Start-Process -FilePath $exe -ArgumentList @($log,'commit','nihao','space') -Wait -PassThru -WindowStyle Hidden
  $result = ''
  if (Test-Path -LiteralPath $log) {
    foreach ($line in (Get-Content -LiteralPath $log -Encoding utf8)) {
      if ($line -like 'result=*') { $result = $line.Substring(7) }
    }
  }
  Say ('probe exit=' + $p.ExitCode + ' committed=' + $result)
  if ([string]::IsNullOrEmpty($result)) { Fail 'session probe committed nothing (no working input session)' }
  Say 'real TSF session verified: typed nihao and committed text'
}
# ---- user stage (never elevated): isolated user dir + real compile + start ----
function Invoke-UserStage([string]$backupRoot, [string]$srcManifest, [string]$expectedServerHash, [string]$dir) {
  Say 'building isolated user data dir (production Rime untouched)'
  New-Item -ItemType Directory -Force -Path $TestRime | Out-Null
  Robo (Join-Path $backupRoot 'rime') $TestRime
  Robo (Join-Path $SourceRoot 'data') $TestRime
  $u = @(Get-ChildItem -LiteralPath $TestRime -Filter '*.userdb*' -Force -ErrorAction SilentlyContinue)
  Say ("personal userdb entries copied: " + $u.Count)
  # 强制重新编译：WeaselDeployer 只在它认为"源比产物新"时才重写 build/，
  # 曾出现配置文件已更新、build/rime_ice.schema.yaml 却保持旧版本的情况
  # （处理器顺序没变，PgDn 一直被 key_binder 吞）。测试部署宁可多花几分钟，
  # 也要保证运行的是刚下发的配置。
  $buildDir = Join-Path $TestRime 'build'
  if (Test-Path -LiteralPath $buildDir) {
    Say 'removing stale build/ to force a clean recompile'
    Remove-Item -LiteralPath $buildDir -Recurse -Force
  }
  Set-UserDir $TestRime
  Invoke-Deployer $dir
  Assert-CompiledConfig $TestRime | Out-Null
  Write-Output 'CONFIG_OK'
  Start-Server $dir
  Assert-Live $dir $expectedServerHash
  Write-Output 'SERVICE_OK'
  if (-not $NoSessionProbe) { Invoke-SessionProbe }
}

function Get-RecordedUserDir([string]$backupRoot) {
  # 备份时把「部署前的原始 RimeUserDir」写进备份根；回退必须还原这个值，
  # 而不是一味清空——否则原本就有自定义用户目录的用户会被改回默认目录。
  $f = Join-Path $backupRoot 'rimeuserdir.txt'
  if (Test-Path -LiteralPath $f) { return ([IO.File]::ReadAllText($f)).Trim() }
  return ''
}
function Restore-Stable([string]$backupRoot, [switch]$NoStart) {
  Assert-Backup $backupRoot
  $origUserDir = Get-RecordedUserDir $backupRoot
  Say ("original RimeUserDir (recorded): [" + $origUserDir + "]")
  try { Stop-Server } catch { Say ("stop warn: " + $_.Exception.Message) }
  Robo (Join-Path $backupRoot 'program') $StableDir
  Assert-Manifest $StableDir (Join-Path $backupRoot 'program.sha256') | Out-Null
  Set-UserDir $origUserDir
  Register-Build $StableDir
  if (Test-Path -LiteralPath $ActiveFile) { Remove-Item -LiteralPath $ActiveFile -Force }
  if (-not $NoStart) { Start-Server $StableDir; Assert-Live $StableDir '' $origUserDir }
  Say 'stable build restored'
}
function Invoke-Elevated([string]$action, [string]$extra) {
  $args = '-NoProfile -ExecutionPolicy Bypass -File "' + $PSCommandPath + '" -Action ' + $action + ' -Machine ' + $extra
  try {
    $p = Start-Process -FilePath powershell.exe -ArgumentList $args -Verb RunAs -Wait -PassThru
    return $p.ExitCode
  } catch {
    Say ('ELEVATION REFUSED: ' + $_.Exception.Message)
    return 2
  }
}
function Do-AutoRollback {
  try {
    $code = Invoke-Elevated 'rollback' ''
    Say ("auto rollback elevated exit=" + $code)
    if ($code -ne 0) { Fail 'auto rollback elevated failed' }
    Start-Server $StableDir
    Assert-Live $StableDir ''
    Say 'AUTO ROLLBACK DONE (stable single-row live)'
    Write-Output 'ROLLBACK_OK'
  } catch { Say ("AUTO ROLLBACK ERROR: " + $_.Exception.Message) }
}

Say "===== deploy-multirow $Action $VersionTag $(Get-Date -Format o) ====="
Say ('admin=' + (Test-Admin) + ' script=' + $PSCommandPath)

# ------------------------------------------------------------------ backup
if ($Action -eq 'backup') {
  $stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
  $root = Join-Path $BackupRoot $stamp
  New-Item -ItemType Directory -Force -Path $root | Out-Null
  Say "backup root: $root"
  $started = $false
  try {
    Say 'stopping service for consistent snapshot (LevelDB needs no writer)'
    Stop-Server; $started = $true
    Robo $StableDir (Join-Path $root 'program')
    Robo $RimeDir (Join-Path $root 'rime')
    Write-Manifest (Join-Path $root 'program') (Join-Path $root 'program.sha256')
    Write-Manifest (Join-Path $root 'rime') (Join-Path $root 'rime.sha256')
    # 记录部署前的原始用户目录（可能本来就没有 = 默认 %APPDATA%\Rime），回退时按此还原。
    $prevUserDir = (Get-ItemProperty -LiteralPath $UserKey -Name RimeUserDir -ErrorAction SilentlyContinue).RimeUserDir
    [IO.File]::WriteAllText((Join-Path $root 'rimeuserdir.txt'), [string]$prevUserDir, (New-Object System.Text.UTF8Encoding($false)))
    Say ("recorded original RimeUserDir: [" + $prevUserDir + "]")
    Say 'verifying backup hashes BEFORE writing pointer'
    Assert-Backup $root
    Set-Content -LiteralPath $Pointer -Value '' -Encoding ascii -Force
    [IO.File]::WriteAllText($Pointer, $root, (New-Object System.Text.UTF8Encoding($false)))
    Say "backup pointer -> $root"
  } catch {
    Say ("BACKUP FAILED: " + $_.Exception.Message)
    if ($started) { try { Start-Server $StableDir } catch { Say ('restart failed: ' + $_.Exception.Message) } }
    Write-Output 'BACKUP_FAIL'
    exit 1
  } finally {
    if ($started) { try { Start-Server $StableDir } catch { Say ('restart failed: ' + $_.Exception.Message) } }
  }
  Write-Output 'BACKUP_OK'
  Say 'BACKUP DONE'
  exit 0
}

# ------------------------------------------------------------------ deploy
if ($Action -eq 'deploy') {
  # ---- (1) build artifacts
  if (-not (Test-Path -LiteralPath (Join-Path $SourceRoot 'WeaselServer.exe'))) { Fail "source missing: $SourceRoot" }
  $srcManifest = Join-Path $SourceRoot 'SOURCE.sha256'
  $srcCount = Assert-Manifest $SourceRoot $srcManifest
  $expectedServerHash = ''
  foreach ($line in (Get-Content -LiteralPath $srcManifest)) {
    if ($line -match 'WeaselServer\.exe\s*$') {
      $parts = $line -split '  ', 3
      if ($parts.Count -eq 3) { $expectedServerHash = $parts[1] }
    }
  }
  if (-not $expectedServerHash) { Fail 'WeaselServer.exe missing from SOURCE.sha256' }
  Write-Output ('BUILD_OK files=' + $srcCount)

  # ---- (2) baseline backup
  if (-not (Test-Path -LiteralPath $Pointer)) { Fail 'no backup pointer; run -Action backup first' }
  $backupRoot = (Get-Content -LiteralPath $Pointer -Raw).Trim()
  Assert-Backup $backupRoot
  Write-Output ('BACKUP_OK root=' + $backupRoot)

  if (-not $Machine) {
    # ---- (3) machine stage only (Program Files + HKLM), inside UAC
    $extra = "-SourceRoot `"$SourceRoot`" -ProjectRoot `"$ProjectRoot`" -VersionTag `"$VersionTag`""
    $code = Invoke-Elevated 'deploy' $extra
    if ($code -ne 0) {
      Say ("machine stage failed or was refused, exit=" + $code)
      Write-Output 'DEPLOY_OK=NO'
      if ($code -eq 2) { Say 'UAC was refused; nothing was changed.'; exit 2 }
      Do-AutoRollback | Out-Null
      exit 1
    }
    if (-not (Test-Path -LiteralPath (Join-Path $MultiDir 'WeaselServer.exe'))) { Fail 'machine stage left no installed build' }
    Assert-Manifest $MultiDir $srcManifest | Out-Null
    Write-Output ('DEPLOY_OK dir=' + $MultiDir)

    # ---- (4) user stage: isolated user dir, real config compilation, start, verify
    try {
      Invoke-UserStage $backupRoot $srcManifest $expectedServerHash $MultiDir | Out-Null
    } catch {
      Say ("DEPLOY FAILED (user stage): " + $_.Exception.Message)
      Do-AutoRollback | Out-Null
      exit 1
    }
    Say 'DEPLOY DONE (multirow live, stable build preserved)'
    exit 0
  }

  # ---- elevated machine stage (no user config, no UI, no server start)
  try {
    Say 'stopping service before binary switch'
    Stop-Server
    Say 'staging new build outside installs'
    if (Test-Path -LiteralPath $StageDir) { Remove-Item -LiteralPath $StageDir -Recurse -Force }
    Robo $SourceRoot $StageDir
    Assert-Manifest $StageDir $srcManifest | Out-Null
    Say 'staged build hash verified'
    Say ('independent version dir: ' + $MultiDir)
    if (Test-Path -LiteralPath $MultiDir) { Remove-Item -LiteralPath $MultiDir -Recurse -Force }
    Robo $StageDir $MultiDir
    Assert-Manifest $MultiDir $srcManifest | Out-Null
    # 运行时依赖必须齐全：缺 WinSparkle.dll 时 WeaselServer 启动即弹「系统错误」并退出，
    # 表现是候选窗口完全消失、服务进程数变 0（上一轮就是这样误判成"多排不工作"）。
    foreach ($need in @('WeaselServer.exe', 'WinSparkle.dll', 'rime.dll', 'weaselx64.dll', 'weasel.dll', 'start_service.bat')) {
      if (-not (Test-Path -LiteralPath (Join-Path $MultiDir $need))) { Fail "installed dir missing runtime file: $need" }
    }
    Say 'independent version directory installed (runtime deps complete)'
    # 旧版本的版本目录必须清掉：上一轮遗留的目录缺 WinSparkle.dll，
    # 只要被任何入口（Run 键/快捷方式/手点 exe）拉起就会弹「系统错误」，
    # 这正是用户看到的那个弹窗。只删本产品自己的 multirow-* 目录。
    Get-ChildItem -LiteralPath (Split-Path -Parent $MultiDir) -Directory -Filter 'XiaozhuIME-multirow-*' -ErrorAction SilentlyContinue |
      Where-Object { $_.FullName -ne $MultiDir } |
      ForEach-Object {
        try { Remove-Item -LiteralPath $_.FullName -Recurse -Force; Say ('removed stale version dir: ' + $_.FullName) }
        catch { Say ('stale dir not removable (harmless): ' + $_.FullName) }
      }
    Register-Build $MultiDir
    Set-Content -LiteralPath $ActiveFile -Value $MultiDir -Encoding utf8
    Say 'elevated deploy OK (service intentionally left stopped for user stage)'
    exit 0
  } catch {
    Say ("ELEVATED DEPLOY FAILED: " + $_.Exception.Message)
    exit 1
  }
}

# ------------------------------------------------------------------ user
# Re-runnable user stage only (never elevated): sets RimeUserDir to the
# isolated dir, copies data, really compiles it with WeaselDeployer,
# starts the installed multirow server in this session and verifies it.
if ($Action -eq 'user') {
  if (Test-Admin) { Say 'WARNING: running elevated; server may start with admin token' }
  if (-not (Test-Path -LiteralPath $ActiveFile)) { Fail 'no active dir; run -Action deploy first' }
  $installed = (Get-Content -LiteralPath $ActiveFile -Raw).Trim()
  if (-not (Test-Path -LiteralPath (Join-Path $installed 'WeaselServer.exe'))) { Fail "installed build missing: $installed" }
  Say ('active install: ' + $installed)
  if (-not (Test-Path -LiteralPath $Pointer)) { Fail 'no backup pointer; run -Action backup first' }
  $backupRoot = (Get-Content -LiteralPath $Pointer -Raw).Trim()
  Assert-Backup $backupRoot
  $srcManifest = Join-Path $SourceRoot 'SOURCE.sha256'
  $expectedServerHash = ''
  if (Test-Path -LiteralPath $srcManifest) {
    foreach ($line in (Get-Content -LiteralPath $srcManifest)) {
      if ($line -match 'WeaselServer\.exe\s*$') {
        $parts = $line -split '  ', 3
        if ($parts.Count -eq 3) { $expectedServerHash = $parts[1] }
      }
    }
  }
  try {
    Invoke-UserStage $backupRoot $srcManifest $expectedServerHash $installed | Out-Null
  } catch {
    Say ("USER STAGE FAILED: " + $_.Exception.Message)
    Do-AutoRollback | Out-Null
    exit 1
  }
  Say 'USER STAGE DONE (multirow live in this session)'
  exit 0
}

# ------------------------------------------------------------------ rollback
if ($Action -eq 'rollback') {
  if (-not (Test-Path -LiteralPath $Pointer)) { Fail 'no backup pointer; nothing to roll back' }
  $backupRoot = (Get-Content -LiteralPath $Pointer -Raw).Trim()
  if (-not $Machine) {
    $code = Invoke-Elevated 'rollback' ''
    if ($code -ne 0) { Fail "elevated rollback exit=$code" }
    Say 'elevated rollback OK'
    Start-Server $StableDir
    Assert-Live $StableDir ''
    Say 'ROLLBACK DONE (stable single-row live)'
    exit 0
  }
  Restore-Stable $backupRoot -NoStart
  exit 0
}

# ------------------------------------------------------------------ verify
if ($Action -eq 'verify') {
  # verify 是 cmd 入口第 3 步的放行闸门，必须"不合格即非零退出"。
  # 早期版本无论查到什么都 exit 0，等于把用户手工核对这一步也变成假通过。
  $bad = New-Object System.Collections.ArrayList
  $procs = ServerProcs
  Say ("servers=" + $procs.Count)
  if ($procs.Count -ne 1) { [void]$bad.Add('server count != 1') }
  foreach ($p in $procs) {
    $h = ''
    if (Test-Path -LiteralPath $p.ExecutablePath) { $h = (Sha $p.ExecutablePath).Substring(0,16) }
    Say ("  pid=" + $p.ProcessId + " path=" + $p.ExecutablePath + " sha16=" + $h)
    if ($p.ExecutablePath) {
      $root = Split-Path -Parent $p.ExecutablePath
      foreach ($need in @('WinSparkle.dll','rime.dll','weaselx64.dll')) {
        if (-not (Test-Path -LiteralPath (Join-Path $root $need))) {
          Say ("  MISSING runtime file in live dir: " + $need)
          [void]$bad.Add('live dir missing ' + $need)
        }
      }
    } else { [void]$bad.Add('server executable path unreadable') }
  }
  $v = (Get-ItemProperty -LiteralPath $UserKey -Name RimeUserDir -ErrorAction SilentlyContinue).RimeUserDir
  Say ("RimeUserDir=" + $v)
  $active = ''
  $isMulti = $false
  if (Test-Path -LiteralPath $ActiveFile) { $active = (Get-Content -LiteralPath $ActiveFile -Raw).Trim(); Say ("active dir=" + $active) }
  if ($procs.Count -eq 1 -and $procs[0].ExecutablePath) {
    $isMulti = [bool]($active -and $procs[0].ExecutablePath -like ($active + '\*'))
    if ($isMulti) {
      Say 'live build = multirow test build'
      if ($v -ne $TestRime) { Say ("  expected RimeUserDir=" + $TestRime); [void]$bad.Add('multirow live but RimeUserDir is not the isolated dir') }
    } else {
      Say 'live build = stable single-row'
      if ($v) { [void]$bad.Add('stable live but RimeUserDir still overridden') }
    }
  }
  if (Test-Path -LiteralPath $Pointer) { Say ("backup pointer=" + (Get-Content -LiteralPath $Pointer -Raw).Trim()) } else { Say 'backup pointer=none'; [void]$bad.Add('no backup pointer') }
  $prod = @(Get-ChildItem -LiteralPath $RimeDir -Filter '*.userdb*' -Recurse -Force -ErrorAction SilentlyContinue)
  Say ("production userdb entries: " + $prod.Count)
  if ($prod.Count -lt 1) { [void]$bad.Add('production dictionary missing') }
  # 隔离目录与编译产物的检查只在「多排真的在跑」时才作为放行条件：
  # 稳定单排状态下这套测试目录不该影响单排健康度判定。
  if ($isMulti -and -not (Test-Path -LiteralPath $TestRime)) {
    Say 'isolated userdir: missing'; [void]$bad.Add('isolated userdir missing')
  } elseif ($isMulti) {
    $t = @(Get-ChildItem -LiteralPath $TestRime -Filter '*.userdb*' -Recurse -Force -ErrorAction SilentlyContinue)
    Say ("isolated userdb entries: " + $t.Count)
    $built = Join-Path $TestRime 'build\rime_ice.schema.yaml'
    if (Test-Path -LiteralPath $built) {
      $txt = Get-Content -LiteralPath $built -Raw
      $g = ($txt -match 'xiaozhu_grid_processor')
      $s = ($txt -match 'page_size:\s*36')
      Say ('compiled schema grid processor: ' + ($(if ($g) { 'yes' } else { 'no' })))
      Say ('compiled schema page_size 36: ' + ($(if ($s) { 'yes' } else { 'no' })))
      if (-not ($g -and $s)) { [void]$bad.Add('compiled schema lacks grid config') }
    } else { Say 'compiled schema: missing'; [void]$bad.Add('compiled schema missing') }
  }
  if ($bad.Count -gt 0) {
    foreach ($b in $bad) { Say ('VERIFY NG: ' + $b) }
    Write-Output 'VERIFY_FAIL'
    exit 1
  }
  Write-Output 'VERIFY_OK'
  exit 0
}
