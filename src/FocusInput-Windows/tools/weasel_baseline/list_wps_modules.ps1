$ids = @(Get-Process -Name wps -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Id)
foreach ($id in $ids) {
  Write-Output "PID $id"
  try {
    $p = Get-Process -Id $id -ErrorAction Stop
    $matched = $p.Modules | Where-Object { $_.ModuleName -match 'weasel|rime|focus_tsf|imm32|msctf' }
    if (-not $matched) { Write-Output "(no weasel/rime/focus_tsf module)" }
    $matched | ForEach-Object { $_.FileName }
  } catch {
    Write-Output $_.Exception.Message
  }
}
