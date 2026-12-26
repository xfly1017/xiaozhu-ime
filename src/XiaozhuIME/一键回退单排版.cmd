@echo off
setlocal EnableExtensions
cd /d "%~dp0"

set "PS=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe -NoProfile -ExecutionPolicy Bypass -File"

echo ==================================================================
echo    小住输入法  回退到稳定单排版
echo ==================================================================
echo    将恢复：程序目录、CLSID 注册、Run 键、WeaselRoot、用户目录设置
echo    将保留：个人词库（%APPDATA%\Rime 与隔离测试目录都不删除）
echo ==================================================================
echo.

%PS% "tools\deploy-multirow.ps1" -Action rollback
set "RC=%ERRORLEVEL%"
echo.
if "%RC%"=="0" (
  echo    回退完成，当前运行稳定单排版。
) else (
  echo    回退失败（exit=%RC%），请查看日志：
  echo    %LOCALAPPDATA%\XiaozhuIME\logs\deploy-multirow.log
)
pause
exit /b %RC%
