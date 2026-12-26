@echo off
setlocal
set "ROOT=%~dp0.."
set "PYTHON=%ROOT%\.venv-transfer\Scripts\python.exe"
if not exist "%PYTHON%" (
  echo Missing transfer environment. Create it and install scripts\requirements-transfer-build.txt.
  exit /b 1
)
"%PYTHON%" -m PyInstaller --noconfirm --onedir --contents-directory transfer-runtime --windowed --add-data "%ROOT%\scripts\file_page.html;." --name focus-quick-transfer --distpath "%ROOT%\build-transfer\dist" --workpath "%ROOT%\build-transfer\work" --specpath "%ROOT%\build-transfer" "%ROOT%\scripts\quick_transfer_page.py"
if errorlevel 1 exit /b %ERRORLEVEL%
"%PYTHON%" "%ROOT%\scripts\transfer_bundle.py" "%ROOT%\build-transfer\dist\focus-quick-transfer" "%ROOT%\build-core-release\bin"
exit /b %ERRORLEVEL%
