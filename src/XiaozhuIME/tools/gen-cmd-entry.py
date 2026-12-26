#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""生成两个双击入口 .cmd（GBK + CRLF）。

中文 Windows 的 cmd.exe 按系统 ANSI 代码页（936/GBK）解析批处理，
UTF-8 批处理里的中文会截断命令行，因此这里统一用 GBK 写出。
入口本身只做编排：所有真实逻辑都在 PowerShell 脚本里。
"""
from pathlib import Path

INSTALL = r"""@echo off
setlocal EnableExtensions
cd /d "%~dp0"

set "PS=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe -NoProfile -ExecutionPolicy Bypass -File"
set "STATE=%LOCALAPPDATA%\XiaozhuIME"
set "PTR=%STATE%\multirow-last-backup.txt"
set "LOGDIR=%STATE%\logs"

echo ==================================================================
echo    小住输入法  多排候选测试版  一键安装
echo ==================================================================
echo    步骤 1  校验安装包、复用或建立一致性备份
echo    步骤 2  机器级安装（仅此步会弹一次管理员确认）
echo    步骤 3  用户级配置编译、启动服务（普通权限）
echo    步骤 4  实机验收：单排/多排/活动行/数字选词/翻页/性能
echo ==================================================================
echo.

echo [1/4] 检查备份...
if exist "%PTR%" (
  echo       已有备份指针，直接复用，不覆盖旧备份：
  type "%PTR%"
  echo.
) else (
  echo       未发现备份，先做一致性备份...
  %PS% "tools\deploy-multirow.ps1" -Action backup
  if errorlevel 1 (
    echo.
    echo [失败] 备份未通过校验，已中止，系统未做任何改动。
    goto :fail
  )
)

echo [2/4] 部署多排程序（即将弹出管理员确认，请点“是”）...
%PS% "tools\deploy-multirow.ps1" -Action deploy
set "DEPLOY_RC=%ERRORLEVEL%"
echo.
echo       deploy exit = %DEPLOY_RC%
if not "%DEPLOY_RC%"=="0" goto :deploy_failed

echo [3/4] 复核运行状态、隔离词库与编译后的配置...
%PS% "tools\deploy-multirow.ps1" -Action verify
set "USER_RC=%ERRORLEVEL%"
echo       verify exit = %USER_RC%
if not "%USER_RC%"=="0" goto :user_failed

echo [4/4] 实机验收...
%PS% "tools\accept-multirow.ps1"
set "ACCEPT_RC=%ERRORLEVEL%"
echo.
echo       accept exit = %ACCEPT_RC%
if not "%ACCEPT_RC%"=="0" goto :accept_failed

echo.
echo ==================================================================
echo    结果：部署 + 实机验收全部通过
echo ==================================================================
echo    验收报告：%CD%\evidence\accept-report.txt
echo    性能报告：%CD%\evidence\bench-report.txt
echo    部署日志：%LOGDIR%\deploy-multirow.log
echo    验收日志：%LOGDIR%\accept-multirow.log
echo.
echo    如需回退，双击 一键回退单排版.cmd
echo ==================================================================
pause
exit /b 0

:deploy_failed
echo.
echo ==================================================================
echo    部署失败或管理员确认被取消（exit=%DEPLOY_RC%）
echo ==================================================================
if "%DEPLOY_RC%"=="2" (
  echo    你取消了管理员确认，或系统拒绝提权。系统未做任何改动，仍是原来的单排版。
) else (
  echo    部署过程失败，脚本已尝试自动回退到稳定单排版。
  echo    日志：%LOGDIR%\deploy-multirow.log
)
pause
exit /b %DEPLOY_RC%

:user_failed
echo.
echo ==================================================================
echo    程序已安装，但复核未通过（exit=%USER_RC%）
echo ==================================================================
echo    当前状态不是"多排已就绪"，没有把它记成通过。
echo    日志：%LOGDIR%\deploy-multirow.log
echo    想看具体哪一项不合格，搜日志里的 VERIFY NG 或 FAIL: 行。
echo    如想立刻回到单排版，双击 一键回退单排版.cmd
pause
exit /b %USER_RC%

:accept_failed
echo.
echo ==================================================================
echo    程序已安装，但实机验收未通过（exit=%ACCEPT_RC%）
echo ==================================================================
if "%ACCEPT_RC%"=="2" (
  echo    运行中的服务不是多排版，验收未执行（未记为通过）。
) else (
  echo    交互验收失败，脚本已尝试回退并复核恢复结果。
  echo    报告：%CD%\evidence\accept-report.txt
  echo    日志：%LOGDIR%\accept-multirow.log
)
pause
exit /b %ACCEPT_RC%

:fail
pause
exit /b 1
"""

ROLLBACK = r"""@echo off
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
"""


def write(name: str, body: str) -> None:
    path = Path(__file__).resolve().parent.parent / name
    text = body.replace("\r\n", "\n").replace("\n", "\r\n")
    path.write_bytes(text.encode("gbk"))
    print(f"{name}: {len(text.encode('gbk'))} bytes, gbk+crlf")


if __name__ == "__main__":
    write("一键安装多排测试版.cmd", INSTALL)
    write("一键回退单排版.cmd", ROLLBACK)
