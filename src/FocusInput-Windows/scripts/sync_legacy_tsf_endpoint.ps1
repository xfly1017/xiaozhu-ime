param([Parameter(Mandatory=$true)][string]$SourceDll)
$ErrorActionPreference = 'Stop'
$targetRoot = Join-Path $env:ProgramFiles 'FocusInput'
$source = [IO.Path]::GetFullPath($SourceDll)
if (-not $source.StartsWith($targetRoot + '\mature\x64\', [StringComparison]::OrdinalIgnoreCase)) { throw 'Unexpected compatibility source' }
$sourceRoot = Split-Path -Parent $source
$files = @(Get-ChildItem -LiteralPath (Join-Path $sourceRoot 'resources\share') -Recurse -File)
$backup = Join-Path $targetRoot ('retired-endpoint-' + [guid]::NewGuid().ToString('N'))
$changes = @()
try {
    foreach ($file in @($files) + @(Get-Item -LiteralPath $source)) {
        $relative = $file.FullName.Substring($sourceRoot.Length + 1)
        $target = [IO.Path]::GetFullPath((Join-Path $targetRoot $relative))
        if (-not $target.StartsWith($targetRoot + '\', [StringComparison]::OrdinalIgnoreCase)) { throw 'Unexpected compatibility target' }
        $hash = (Get-FileHash -LiteralPath $file.FullName).Hash
        if ((Test-Path -LiteralPath $target) -and (Get-FileHash -LiteralPath $target).Hash -eq $hash) { continue }
        $saved = Join-Path $backup $relative
        $existed = Test-Path -LiteralPath $target
        if ($existed) {
            New-Item -ItemType Directory -Path (Split-Path -Parent $saved) -Force | Out-Null
            Move-Item -LiteralPath $target -Destination $saved
            if (Test-Path -LiteralPath $target) { throw 'Compatibility source still exists after rename' }
        }
        $changes += @{target=$target; saved=$saved; existed=$existed}
        New-Item -ItemType Directory -Path (Split-Path -Parent $target) -Force | Out-Null
        Copy-Item -LiteralPath $file.FullName -Destination $target
        if ((Get-FileHash -LiteralPath $target).Hash -ne $hash) { throw 'Compatibility hash mismatch' }
    }
} catch {
    for ($i=$changes.Count-1; $i -ge 0; $i--) {
        $change = $changes[$i]
        if (Test-Path -LiteralPath $change.target) { Remove-Item -LiteralPath $change.target }
        if ($change.existed) { Move-Item -LiteralPath $change.saved -Destination $change.target }
    }
    throw
}
