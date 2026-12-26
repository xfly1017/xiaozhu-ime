@echo off
REM ===========================================================================
REM reload_tsf.cmd - make a freshly installed focus_tsf.dll take effect
REM                  WITHOUT rebooting Windows.
REM
REM Why this works: the TSF DLL is loaded once per process and stays mapped
REM while the process lives. Restarting Windows is never required; only the
REM long-lived processes that loaded the DLL have to be restarted.
REM Only explorer.exe is restarted automatically (2 seconds, taskbar blinks).
REM
REM IMPORTANT: run this from a NORMAL (non-elevated) window. Restarting
REM explorer as administrator would give the shell an elevated token, which
REM is a security risk.
REM
REM This file must stay PURE ASCII (cmd.exe parses it with the OEM code page).
REM ===========================================================================

setlocal
set "SCRIPT_DIR=%~dp0"
set "PS1=%SCRIPT_DIR%reload_tsf.ps1"

if not exist "%PS1%" (
    echo [ERROR] Cannot find "%PS1%"
    exit /b 1
)

powershell -NoProfile -ExecutionPolicy Bypass -File "%PS1%" %*

echo.
pause
