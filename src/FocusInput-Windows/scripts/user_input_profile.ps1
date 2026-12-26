param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('enable', 'disable')]
    [string]$Action,
    [switch]$AllowLegacy
)
if ($Action -eq 'enable' -and -not $AllowLegacy) {
    throw '小住已改用官方 Weasel。重新启用旧版专注输入法入口需要 -AllowLegacy。'
}

$tip = '0804:{7F3A1C42-9B5E-4D18-9A2F-6C8D1E4B7735}{2B6D9E18-4F3C-4A92-BE71-05D83A9622C4}'
$languages = Get-WinUserLanguageList
$chinese = $languages | Where-Object { $_.LanguageTag -eq 'zh-Hans-CN' } | Select-Object -First 1
if ($null -eq $chinese) {
    throw 'zh-Hans-CN is not present in the current user language list.'
}

$present = $chinese.InputMethodTips.Contains($tip)
if ($Action -eq 'enable' -and -not $present) {
    $chinese.InputMethodTips.Add($tip)
    Set-WinUserLanguageList -LanguageList $languages -Force
} elseif ($Action -eq 'disable' -and $present) {
    $chinese.InputMethodTips.Remove($tip)
    Set-WinUserLanguageList -LanguageList $languages -Force
}

$current = Get-WinUserLanguageList |
    Where-Object { $_.LanguageTag -eq 'zh-Hans-CN' } |
    Select-Object -First 1
Write-Output ('focus-tip-present=' + $current.InputMethodTips.Contains($tip))
