# 旧版 libime / 自研 TSF 的安装入口已经停用。
# 安装脚本在修改注册表之前调用 Assert-XiaozhuLegacyRetired。
function Assert-XiaozhuLegacyRetired {
    param([switch]$AllowLegacy)
    if ($AllowLegacy) { return }
    throw @"
小住 Windows 已改用官方 Weasel。
此脚本会重新注册旧版 libime 或自研 TSF，默认不再执行。
只有明确回退到旧入口时，才追加 -AllowLegacy。
"@
}
