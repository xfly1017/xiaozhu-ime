<#
  Build XiaozhuIME Weasel (official 0.17.4 + xiaozhu multirow grid patch).
  Run from PowerShell on your LOCAL machine. The sandbox blocks the native
  toolchain, so this script is meant for the user's own Windows session.

  Fixes over the previous version:
    - loads vcvars64.bat before calling the upstream build.bat, so the VS
      toolchain (including the C++ build driver) is on PATH
    - does not trust build.bat exit code: upstream prints "error building
      weasel" but still exits 0
    - removes stale outputs before building
    - verifies each required boost lib for BOTH x32 and x64 (not just count)
    - verifies output PE architecture and fails hard on missing files
#>
param(
  [string]$WeaselRoot = 'D:\XiaozhuIME\src\XiaozhuIME\vendor\weasel',
  [string]$BoostRoot = 'D:\XiaozhuIME\src\FocusInput-Windows\.deps\boost_1_87_0',
  [string]$VsRoot = 'D:\dev\VS2022',
  [switch]$SkipBoost
)

$ErrorActionPreference = 'Stop'
$log = Join-Path $WeaselRoot 'xiaozhu-build.log'
$buildLogRaw = Join-Path $WeaselRoot 'xiaozhu-upstream-build.log'
function Say([string]$m) {
  $line = "[$(Get-Date -Format 'HH:mm:ss')] $m"
  Write-Host $line
  $line | Out-File -LiteralPath $log -Append -Encoding utf8
}
function Require([bool]$condition, [string]$message) {
  if (-not $condition) { throw $message }
}
function Get-PeArch([string]$path) {
  $fs = New-Object System.IO.FileStream($path, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read)
  try {
    $br = New-Object System.IO.BinaryReader($fs)
    $fs.Position = 0x3C
    $peOffset = $br.ReadUInt32()
    $fs.Position = $peOffset
    $sig = $br.ReadUInt32()
    if ($sig -ne 0x4550) { return 'unknown' }
    $machine = $br.ReadUInt16()
    if ($machine -eq 0x014C) { return 'x86' }
    if ($machine -eq 0x8664) { return 'x64' }
    if ($machine -eq 0xAA64) { return 'arm64' }
    return ('machine=0x{0:X4}' -f $machine)
  } finally { $fs.Dispose() }
}

"===== XiaozhuIME Weasel build $(Get-Date -Format o) =====" | Out-File -LiteralPath $log -Encoding utf8

# --- 1. preconditions ---
$toolset = Join-Path $VsRoot 'VC\Tools\MSVC\14.44.35207'
$atlBase = Join-Path $toolset 'atlmfc\include\atlbase.h'
Require (Test-Path -LiteralPath $atlBase) "ATL missing: $atlBase (run install-atl-admin.ps1 first)"
Say "ATL OK: $atlBase"
foreach ($f in @('lib\rime.lib','lib64\rime.lib','include\rime_api.h','output\data\essay.txt','output\data\opencc\TSCharacters.ocd2')) {
  $p = Join-Path $WeaselRoot $f
  Require (Test-Path -LiteralPath $p) "Missing precondition: $p"
}
Say 'librime + data preconditions OK'
Require (Test-Path -LiteralPath (Join-Path $BoostRoot 'boost\version.hpp')) "Boost source missing: $BoostRoot"
Say "Boost source OK: $BoostRoot"
$vcvars = Join-Path $VsRoot 'VC\Auxiliary\Build\vcvars64.bat'
Require (Test-Path -LiteralPath $vcvars) "VC environment script missing: $vcvars"

# --- 2. boost static libs: check per architecture, not by file count ---
$stageLib = Join-Path $BoostRoot 'stage\lib'
$boostLibs = @('atomic','chrono','container','date_time','exception','filesystem',
               'serialization','system','thread','wserialization')
function Find-BoostLib([string]$name, [string]$arch) {
  $pattern = "libboost_$name-*-mt-s-$arch-*.lib"
  return @(Get-ChildItem -LiteralPath $stageLib -Filter $pattern -ErrorAction SilentlyContinue)
}
$missing = @()
foreach ($name in $boostLibs) {
  foreach ($arch in @('x32','x64')) {
    if (@(Find-BoostLib $name $arch).Count -eq 0) { $missing += "$name/$arch" }
  }
}
if ($missing.Count -gt 0) {
  Say "Boost libs missing for: $($missing -join ', ')"
  Require (-not $SkipBoost) 'Boost libs incomplete and -SkipBoost was set'
  $b2 = Join-Path $BoostRoot 'b2.exe'
  if (-not (Test-Path -LiteralPath $b2)) {
    Say 'Running boost bootstrap ...'
    cmd /d /c ' "' + $vcvars + '" >nul 2>&1 && cd /d "' + $BoostRoot + '" && call bootstrap.bat'
    Require ($LASTEXITCODE -eq 0) 'boost bootstrap failed'
  }
  Require (Test-Path -LiteralPath $b2) 'b2.exe not produced by bootstrap'
  $common = '-j8 --with-atomic --with-chrono --with-container --with-date_time --with-exception --with-filesystem --with-serialization --with-system --with-thread --with-wserialization link=static runtime-link=static --build-type=complete define=BOOST_USE_WINAPI_VERSION=0x0603'
  Say 'Building boost x86 ...'
  cmd /d /c ' "' + $vcvars + '" >nul 2>&1 && cd /d "' + $BoostRoot + '" && b2 ' + $common + ' architecture=x86 address-model=32 toolset=msvc-14.4 stage'
  Require ($LASTEXITCODE -eq 0) 'boost x86 build failed'
  Say 'Building boost x64 ...'
  cmd /d /c ' "' + $vcvars + '" >nul 2>&1 && cd /d "' + $BoostRoot + '" && b2 ' + $common + ' architecture=x86 address-model=64 toolset=msvc-14.4 stage'
  Require ($LASTEXITCODE -eq 0) 'boost x64 build failed'
  $missing = @()
  foreach ($name in $boostLibs) {
    foreach ($arch in @('x32','x64')) {
      if (@(Find-BoostLib $name $arch).Count -eq 0) { $missing += "$name/$arch" }
    }
  }
  Require ($missing.Count -eq 0) "Boost libs still missing after build: $($missing -join ', ')"
} else {
  Say 'Boost libs OK for x32 + x64 (all required libraries present)'
}

# --- 2b. toolset tag alias: boost auto-link (1.87) only knows up to vc143,
# but b2 with MSVC 14.44 names libs "vc144". Create vc143 aliases (hardlinks)
# so the compiler's auto-link can find them. Existing vc144 files are kept.
$vc144 = @(Get-ChildItem -LiteralPath $stageLib -Filter 'libboost_*-vc144-*.lib' -File -ErrorAction SilentlyContinue)
$aliasCount = 0
foreach ($src in $vc144) {
  $dstName = $src.Name -replace '-vc144-', '-vc143-'
  $dst = Join-Path $stageLib $dstName
  if (Test-Path -LiteralPath $dst) { continue }
  $ok = $false
  try {
    & cmd /d /c ('mklink /H "' + $dst + '" "' + $src.FullName + '"') | Out-Null
    $ok = (Test-Path -LiteralPath $dst)
  } catch {}
  if (-not $ok) {
    try { Copy-Item -LiteralPath $src.FullName -Destination $dst -Force; $ok = (Test-Path -LiteralPath $dst) } catch {}
  }
  if (-not $ok) { throw "Failed to create boost alias: $dstName" }
  $aliasCount++
}
Say "Boost vc143 aliases present: $aliasCount created, $(@(Get-ChildItem -LiteralPath $stageLib -Filter 'libboost_*-vc143-*.lib' -File -ErrorAction SilentlyContinue).Count) total"

# --- 3. remove stale outputs, then build with VS environment loaded ---
$out = Join-Path $WeaselRoot 'output'
$expected = @('weasel.dll','weaselx64.dll','WeaselServer.exe')
$started = Get-Date
$serverExe = Join-Path $out 'WeaselServer.exe'
if (Test-Path -LiteralPath $serverExe) {
  Say 'Stopping output WeaselServer before rebuild ...'
  & $serverExe /q
  Start-Sleep -Milliseconds 500
}
foreach ($name in $expected) {
  $stale = Get-ChildItem -LiteralPath $out -Recurse -File -Filter $name -ErrorAction SilentlyContinue
  if ($stale) {
    $stale | ForEach-Object {
      Say "Removing stale output: $($_.FullName)"
      Remove-Item -LiteralPath $_.FullName -Force -ErrorAction SilentlyContinue
    }
  }
}

# vcvars64.bat does NOT put msbuild.exe on PATH, but upstream build.bat calls
# bare "msbuild.exe". Locate it under VS and prepend its directory to PATH.
$msbuild = Get-ChildItem -LiteralPath (Join-Path $VsRoot 'MSBuild') -Recurse -Filter 'MSBuild.exe' -File -ErrorAction SilentlyContinue |
           Sort-Object { $_.FullName -notmatch '\\amd64\\' } | Select-Object -First 1
Require ($null -ne $msbuild) 'MSBuild.exe not found under VS MSBuild directory'
$msbuildDir = $msbuild.Directory.FullName
Say "MSBuild: $($msbuild.FullName)"

# IMPORTANT: do NOT pipe native cmd stderr through PowerShell while
# ErrorActionPreference=Stop -- harmless stderr (e.g. "del msbuild*.log" when
# no logs exist) becomes NativeCommandError and aborts the script. Instead let
# cmd itself redirect BOTH stdout and stderr into the log file.
$cmd = 'call "' + $vcvars + '" >nul 2>&1 && set "PATH=' + $msbuildDir + ';%PATH%" && cd /d "' + $WeaselRoot + '" && call build.bat weasel > "' + $buildLogRaw + '" 2>&1'
Say 'Running upstream build with VS environment loaded:'
Say "  $cmd"
& cmd /d /c $cmd
$code = $LASTEXITCODE
Say "upstream build.bat exit code = $code (upstream returns 0 even on internal failure)"

# Show the tail on console, and rely on marker scan below (not exit code).
if (Test-Path -LiteralPath $buildLogRaw) {
  Get-Content -LiteralPath $buildLogRaw -Tail 25 | ForEach-Object { Write-Host $_ }
} else {
  Say 'WARNING: upstream build log was not created'
}
Require (Test-Path -LiteralPath $buildLogRaw) 'upstream build log missing - build did not run'

$text = Get-Content -LiteralPath $buildLogRaw -Raw
# build.bat uses /fl1 and /fl2 -> detailed MSBuild errors live in msbuild1.log/msbuild2.log.
$flLogs = @(Get-ChildItem -LiteralPath $WeaselRoot -Filter 'msbuild*.log' -File -ErrorAction SilentlyContinue |
            Where-Object { $_.LastWriteTime -gt $started })
foreach ($fl in $flLogs) {
  $text += "`n" + (Get-Content -LiteralPath $fl.FullName -Raw)
}
if ($text -match 'error building weasel|error MSB\d+|fatal error|LNK\d{4}|error C\d{4}|RC1015') {
  Say 'FAILURE markers found in build logs:'
  Get-Content -LiteralPath $buildLogRaw -Tail 60 | ForEach-Object { Say "  $_" }
  foreach ($fl in $flLogs) {
    Say "  --- $($fl.Name) (error lines) ---"
    Get-Content -LiteralPath $fl.FullName | Select-String -Pattern 'error MSB|error C\d{4}|LNK\d{4}|fatal error' |
      Select-Object -First 30 | ForEach-Object { Say "  $_" }
  }
  throw 'Native build failed; see xiaozhu-upstream-build.log and msbuild*.log'
}

# --- 4. verify outputs and record hashes / architecture / commit ---
Say 'Build outputs:'
$manifest = @()
$missingOutputs = @()
foreach ($name in $expected) {
  $f = Get-ChildItem -LiteralPath $out -Recurse -File -Filter $name -ErrorAction SilentlyContinue |
       Where-Object { $_.FullName -notmatch '\\test\\' -and $_.LastWriteTime -gt $started } |
       Select-Object -First 1
  if (-not $f) {
    $f = Get-ChildItem -LiteralPath $WeaselRoot -Recurse -File -Filter $name -ErrorAction SilentlyContinue |
         Where-Object { $_.FullName -notmatch '\\test\\' -and $_.LastWriteTime -gt $started } |
         Select-Object -First 1
  }
  if (-not $f) {
    Say "  MISSING  $name"
    $missingOutputs += $name
    continue
  }
  $hash = (Get-FileHash -LiteralPath $f.FullName -Algorithm SHA256).Hash
  $arch = Get-PeArch $f.FullName
  Say "  OK  $($f.FullName)  $($f.Length) bytes  $arch  SHA256=$hash"
  $manifest += [pscustomobject]@{ File = $f.FullName; Bytes = $f.Length; Arch = $arch; SHA256 = $hash }
}
$manifest | Export-Csv -LiteralPath (Join-Path $WeaselRoot 'xiaozhu-build-manifest.csv') -NoTypeInformation -Encoding utf8

$head = ''
try { $head = (& git -C $WeaselRoot rev-parse --short HEAD 2>$null | Select-Object -First 1) } catch {}
Say "Weasel source commit: $head"
if ($missingOutputs.Count -gt 0) { throw "Build finished but missing outputs: $($missingOutputs -join ', ')" }
Say "Build succeeded. Manifest: $(Join-Path $WeaselRoot 'xiaozhu-build-manifest.csv')"
