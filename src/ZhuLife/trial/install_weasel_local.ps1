param([switch]$Elevated,[switch]$Rollback)
$ErrorActionPreference='Stop'
$dir='C:\Program Files\XiaozhuIME'
$out=Join-Path $PSScriptRoot '..\.work-weasel\output'
$sync='D:\XiaozhuIME\src\FocusInput-Windows\scripts\windows_rime_sync.py'
$server=Join-Path $dir 'WeaselServer.exe'
$suffix='.before-20261216'
$files=@('weasel.dll','weaselx64.dll','WeaselDeployer.exe','WeaselServer.exe')
$manifest=Get-Content -LiteralPath "$PSScriptRoot\weasel-local.json" -Raw -Encoding UTF8 | ConvertFrom-Json
function Assert-FileHash($file,$expected) {
    if ((Get-FileHash -LiteralPath $file).Hash -ne $expected) { throw "Unexpected file $file" }
}
if ($Elevated) {
    $done=@()
    try {
        foreach ($name in $files) {
            $dest=Join-Path $dir $name
            $source=Join-Path $out $name
            if ($Rollback) {
                Assert-FileHash $dest $manifest.new.$name
                Assert-FileHash "$dest$suffix" $manifest.old.$name
                if (Test-Path -LiteralPath "$dest.replaced") { throw 'Rollback destination occupied' }
            } else {
                Assert-FileHash $dest $manifest.old.$name
                Assert-FileHash $source $manifest.new.$name
                if (Test-Path -LiteralPath "$dest$suffix") { throw 'Backup exists' }
            }
        }
        if (Get-Process WeaselDeployer -ErrorAction SilentlyContinue) { throw 'Deployment busy' }
        Start-Process -FilePath $server -ArgumentList '/quit' -WindowStyle Hidden -Wait
        Start-Sleep -Milliseconds 800
        if (Get-Process WeaselServer -ErrorAction SilentlyContinue) { throw 'Server still running' }
        foreach ($name in $files) {
            $dest=Join-Path $dir $name
            $backup=if ($Rollback) {"$dest.replaced"} else {"$dest$suffix"}
            $source=if ($Rollback) {"$dest$suffix"} else {Join-Path $out $name}
            [IO.File]::Move($dest,$backup)
            $done+=@($dest)
            [IO.File]::Copy($source,$dest)
            if ($Rollback) { Assert-FileHash $dest $manifest.old.$name }
            else { Assert-FileHash $dest $manifest.new.$name }
        }
    } catch {
        foreach ($dest in $done) {
            $backup=if ($Rollback) {"$dest.replaced"} else {"$dest$suffix"}
            if (Test-Path -LiteralPath $dest) { [IO.File]::Move($dest,"$dest.failed-$([guid]::NewGuid())") }
            [IO.File]::Move($backup,$dest)
        }
        throw
    }
    exit 0
}
$argsList=@('-NoProfile','-File',$PSCommandPath,'-Elevated')
if ($Rollback) { $argsList+='-Rollback' }
else {
    Assert-FileHash $sync $manifest.old.sync
    Assert-FileHash "$PSScriptRoot\windows_rime_sync.py" $manifest.new.sync
    if (Test-Path -LiteralPath "$sync$suffix") { throw 'Sync backup exists' }
}
try {
    $p=Start-Process -FilePath (Get-Process -Id $PID).Path -ArgumentList $argsList -Verb RunAs -Wait -WindowStyle Hidden -PassThru
    if ($p.ExitCode -ne 0) { throw "Install failed $($p.ExitCode)" }
    if ($Rollback) {
        Assert-FileHash $sync $manifest.new.sync
        Assert-FileHash "$sync$suffix" $manifest.old.sync
        [IO.File]::Copy("$sync$suffix",$sync,$true)
    } else {
        [IO.File]::Copy("$PSScriptRoot\windows_rime_sync.py","$sync.new")
        [IO.File]::Replace("$sync.new",$sync,"$sync$suffix")
    }
} finally {
    if (!(Get-Process WeaselServer -ErrorAction SilentlyContinue)) {
        Start-Process -FilePath $server -WindowStyle Hidden
    }
}
