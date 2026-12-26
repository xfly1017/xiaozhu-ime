param([switch]$Admin,[switch]$Rollback)
$ErrorActionPreference='Stop'
if (!$Admin) {
    $params=@('-NoProfile','-File',$PSCommandPath,'-Admin')
    if ($Rollback) { $params+='-Rollback' }
    $proc=Start-Process -FilePath (Get-Process -Id $PID).Path -ArgumentList $params -WindowStyle Hidden -Verb RunAs -Wait -PassThru
    exit $proc.ExitCode
}
$manifest=Get-Content -Raw -Encoding utf8 -LiteralPath "$PSScriptRoot\weasel-classic.json" | ConvertFrom-Json
$done=@()
try {
    foreach($name in @('weasel.dll','weaselx64.dll')) {
        $dest="C:\Program Files\XiaozhuIME\$name"
        $src="$PSScriptRoot\..\.work-weasel\output\$name"
        $old=$manifest.old.$name
        $new=$manifest.new.$name
        $suffix='.before-classic-20261216'
        if ($Rollback) {
            $src=$dest+$suffix
            $suffix='.classic-20261216'
            $old,$new=$new,$old
        }
        if ((Get-FileHash -LiteralPath $dest).Hash -ne $old -or (Get-FileHash -LiteralPath $src).Hash -ne $new) {throw 'Version mismatch'}
        [IO.File]::Move($dest,$dest+$suffix)
        $done+=$dest
        [IO.File]::Copy($src,$dest)
        if ((Get-FileHash -LiteralPath $dest).Hash -ne $new) {throw 'Verification failed'}
    }
} catch {
    foreach ($dest in $done) {
        if (Test-Path -LiteralPath $dest) { [IO.File]::Move($dest,"$dest.failed-$([guid]::NewGuid())") }
        [IO.File]::Move($dest+$suffix,$dest)
    }
    throw
}
