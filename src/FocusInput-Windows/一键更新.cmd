@echo off
setlocal
if /I not "%ALLOW_LEGACY%"=="1" (
    echo 小住已改用官方 Weasel。一键更新会恢复旧版入口，已停用。
    echo 只有明确回退时才设置 ALLOW_LEGACY=1。
    exit /b 2
)
set "ROOT=%~dp0"
python "%ROOT%scripts\update_user.py" %*
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" (
    echo [FAILED] FocusInput update returned %RC%.
    pause
    exit /b %RC%
)
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%ROOT%scripts\finish_machine_update.ps1"
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" (
    echo [FAILED] Machine TSF update returned %RC%.
    pause
    exit /b %RC%
)
echo [DONE] Reopen applications that previously loaded the IME DLL.
pause
exit /b 0
