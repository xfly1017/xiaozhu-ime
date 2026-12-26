# 安装和回退共用的检查。这些函数不写注册表，测试可以直接调用。
$script:XiaozhuFocusTip = '0804:{7F3A1C42-9B5E-4D18-9A2F-6C8D1E4B7735}{2B6D9E18-4F3C-4A92-BE71-05D83A9622C4}'

function Test-UserDbName([string]$Name) {
    return $Name -like '*.userdb' -or $Name -like '*.userdb.*'
}

function Get-FileSha256([string]$Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}

function Backup-RimeConfig {
    param(
        [Parameter(Mandatory = $true)][string]$Source,
        [Parameter(Mandatory = $true)][string]$Destination
    )
    if (-not (Test-Path -LiteralPath $Source)) { throw "找不到用户配置：$Source" }
    New-Item -ItemType Directory -Force -Path $Destination | Out-Null
    $manifest = @()
    Get-ChildItem -LiteralPath $Source -Force | ForEach-Object {
        if (Test-UserDbName $_.Name) { return }
        $target = Join-Path $Destination $_.Name
        if ($_.PSIsContainer) {
            & robocopy $_.FullName $target /E /R:1 /W:1 /NFL /NDL /NP /XJ | Out-Null
            if ($LASTEXITCODE -ge 8) { throw "备份目录失败：$($_.FullName)" }
            $manifest += [pscustomobject]@{ name = $_.Name; kind = 'dir' }
        } else {
            Copy-Item -LiteralPath $_.FullName -Destination $target -Force
            $manifest += [pscustomobject]@{ name = $_.Name; kind = 'file'; sha256 = (Get-FileSha256 $target) }
        }
    }
    $manifest | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $Destination 'manifest.json') -Encoding utf8
}

function Test-BackupComplete {
    param([Parameter(Mandatory = $true)][string]$Backup)
    $manifestPath = Join-Path $Backup 'manifest.json'
    if (-not (Test-Path -LiteralPath $manifestPath)) { throw "备份不完整：缺少 manifest.json" }
    $manifest = Get-Content -LiteralPath $manifestPath -Raw -Encoding utf8 | ConvertFrom-Json
    if ($null -eq $manifest) { throw "备份不完整：清单是空的" }
    $items = @($manifest)
    if ($items.Count -eq 0) { throw "备份不完整：清单没有文件" }
    $hasWeasel = $false
    foreach ($item in $items) {
        if (Test-UserDbName $item.name) { throw "备份清单不应包含用户词库 $($item.name)" }
        $path = Join-Path $Backup $item.name
        if (-not (Test-Path -LiteralPath $path)) { throw "备份缺少 $($item.name)" }
        if ($item.kind -eq 'file') {
            $hash = Get-FileSha256 $path
            if ($hash -ne $item.sha256) { throw "备份校验失败：$($item.name)" }
        }
        if ($item.name -eq 'weasel.yaml') { $hasWeasel = $true }
    }
    if (-not $hasWeasel) { throw "备份不完整：没有 weasel.yaml" }
}

function Restore-RimeConfig {
    param(
        [Parameter(Mandatory = $true)][string]$Backup,
        [Parameter(Mandatory = $true)][string]$Destination
    )
    Test-BackupComplete $Backup
    $manifest = @(Get-Content -LiteralPath (Join-Path $Backup 'manifest.json') -Raw -Encoding utf8 | ConvertFrom-Json)
    foreach ($item in $manifest) {
        if (Test-UserDbName $item.name) { throw "拒绝恢复用户词库 $($item.name)" }
        $from = Join-Path $Backup $item.name
        $to = Join-Path $Destination $item.name
        if ($item.kind -eq 'dir') {
            & robocopy $from $to /E /R:1 /W:1 /NFL /NDL /NP /XJ | Out-Null
            if ($LASTEXITCODE -ge 8) { throw "恢复目录失败：$($item.name)" }
        } else {
            Copy-Item -LiteralPath $from -Destination $to -Force
        }
    }
}
