# 用临时目录验证备份、失败恢复和回退不会动个人词库。
$ErrorActionPreference = 'Stop'
. (Join-Path (Split-Path $PSScriptRoot -Parent) 'lib\Xiaozhu.ps1')

$root = Join-Path $env:TEMP ('xiaozhu-install-logic-' + [guid]::NewGuid().ToString('N'))
$user = Join-Path $root 'Rime'
$backup = Join-Path $root 'backup'
New-Item -ItemType Directory -Force -Path (Join-Path $user 'rime_ice.userdb') | Out-Null
Set-Content -LiteralPath (Join-Path $user 'weasel.yaml') -Value "style:`n  color_scheme: original`n" -Encoding utf8
Set-Content -LiteralPath (Join-Path $user 'rime_ice.userdb\marker.txt') -Value 'before' -Encoding utf8

Backup-RimeConfig -Source $user -Destination $backup
Test-BackupComplete $backup
Set-Content -LiteralPath (Join-Path $user 'weasel.yaml') -Value "style:`n  color_scheme: broken`n" -Encoding utf8
Set-Content -LiteralPath (Join-Path $user 'rime_ice.userdb\marker.txt') -Value 'after-install' -Encoding utf8
Set-Content -LiteralPath (Join-Path $user 'rime_ice.userdb\learned.txt') -Value 'new-word' -Encoding utf8

Restore-RimeConfig -Backup $backup -Destination $user
$scheme = Get-Content -LiteralPath (Join-Path $user 'weasel.yaml') -Raw
$marker = Get-Content -LiteralPath (Join-Path $user 'rime_ice.userdb\marker.txt') -Raw
$learned = Test-Path -LiteralPath (Join-Path $user 'rime_ice.userdb\learned.txt')
if ($scheme -notmatch 'original') { throw 'config was not restored' }
if ($marker -notmatch 'after-install') { throw 'user dictionary was overwritten' }
if (-not $learned) { throw 'learning added after backup disappeared' }

$empty = Join-Path $root 'empty-backup'
New-Item -ItemType Directory -Force -Path $empty | Out-Null
$failed = $false
try { Test-BackupComplete $empty } catch { $failed = $true }
if (-not $failed) { throw 'incomplete backup was accepted' }

Remove-Item -LiteralPath $root -Recurse -Force
Write-Output 'install_logic_ok'
