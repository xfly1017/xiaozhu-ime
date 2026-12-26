@echo off
REM ===========================================================================
REM install_tsf.cmd - one-click install of Focus IME (auto-elevates via UAC)
REM
REM IMPORTANT: this file must stay PURE ASCII.
REM cmd.exe parses .bat/.cmd using the OEM code page (GBK on Chinese Windows).
REM Saving it as UTF-8 makes every Chinese character turn into garbage, and the
REM garbage gets executed as commands -> "xxx is not recognized as a command".
REM That is exactly why the earlier install silently failed.
REM ===========================================================================

setlocal
set "SCRIPT_DIR=%~dp0"
set "PS1=%SCRIPT_DIR%install_tsf.ps1"

if not exist "%PS1%" (
    echo [ERROR] Cannot find "%PS1%"
    echo         Run this script from the scripts folder of the repo.
    pause
    exit /b 1
)

echo Requesting administrator rights (click "Yes" on the UAC prompt)...
echo.

powershell -NoProfile -ExecutionPolicy Bypass -Command "$p = Start-Process -FilePath powershell -Verb RunAs -Wait -PassThru -ArgumentList '-NoProfile','-ExecutionPolicy','Bypass','-File','%PS1%'; exit $p.ExitCode"

if errorlevel 1 (
    echo.
    echo [WARN] Elevation was cancelled or failed. Nothing was installed.
    pause
    exit /b 1
)

set "REGISTER=%ProgramFiles%\FocusInput\focus-register.exe"
if not exist "%REGISTER%" (
    echo [ERROR] Installed focus-register.exe was not found.
    pause
    exit /b 2
)
"%REGISTER%" update-user-com
if errorlevel 1 (
    echo [ERROR] Could not update the current user's COM registration.
    pause
    exit /b 2
)
"%REGISTER%" status

echo.
echo Install process finished. Check the status above:
echo   - "C:\Program Files\FocusInput\focus_tsf.dll" must be the NEW build
echo   - restart Notepad / WeChat / browsers so they reload the DLL
echo.
pause
