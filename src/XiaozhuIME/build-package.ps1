# 组装不依赖开发目录的测试包。运行文件来自已经装好的小住目录。
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$stage = Join-Path $root 'dist\XiaozhuIME-test'
$runtime = Join-Path $stage 'runtime'
$source = 'C:\Program Files\XiaozhuIME'
if (-not (Test-Path (Join-Path $source 'WeaselServer.exe'))) {
    throw '找不到已安装的小住运行文件，无法组装测试包。'
}
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Force -Path $runtime | Out-Null
& robocopy $source $runtime /E /R:1 /W:1 /NFL /NDL /NP /XJ | Out-Null
if ($LASTEXITCODE -ge 8) { throw "复制运行文件失败：$LASTEXITCODE" }
Copy-Item (Join-Path $root 'install.ps1') $stage
Copy-Item (Join-Path $root 'rollback.ps1') $stage
Copy-Item (Join-Path $root 'lib') (Join-Path $stage 'lib') -Recurse
Copy-Item (Join-Path $root 'overlay') (Join-Path $stage 'overlay') -Recurse
New-Item -ItemType Directory -Force -Path (Join-Path $stage 'tools') | Out-Null
Copy-Item (Join-Path $root 'tools\deploy_user.exe') (Join-Path $stage 'tools\deploy_user.exe')
Copy-Item (Join-Path $runtime 'LICENSE.txt') (Join-Path $stage 'LICENSE.txt')
@'
小住输入法测试包
Weasel 0.17.4
librime 1.13.1
雾凇拼音（用户目录中已有的方案，安装程序不覆盖学习词库）
许可证：runtime\LICENSE.txt，GNU GPL v3
'@ | Set-Content (Join-Path $stage 'VERSION.txt') -Encoding utf8
$zip = Join-Path $root 'dist\XiaozhuIME-test.zip'
if (Test-Path $zip) { Remove-Item $zip -Force }
Add-Type -AssemblyName System.IO.Compression.FileSystem
[System.IO.Compression.ZipFile]::CreateFromDirectory($stage, $zip)
$hash = Get-FileHash -LiteralPath $zip -Algorithm SHA256
'{0}  {1}' -f $hash.Hash.ToLowerInvariant(), $zip
Set-Content (Join-Path $root 'dist\SHA256.txt') $hash.Hash.ToLowerInvariant() -Encoding ascii
