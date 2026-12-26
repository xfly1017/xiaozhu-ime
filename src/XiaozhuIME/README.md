# 小住输入法 Windows 测试版

本页记录早期 Windows 测试包。2026-12-17 的候选窗、部署和回退步骤见[现役指南](../FocusInput-Windows/docs/CURRENT_RUNTIME.md)。

这一版直接使用官方 Weasel 0.17.4、它自带的 librime 1.13.1 和已经部署的雾凇拼音。小住只加品牌主题、网址原文和安装切换。没有第二套 TSF，也没有第二套候选窗口。

## 初次切换时的记录

程序目录是 `C:\Program Files\XiaozhuIME`。当前正在运行的服务是这个目录里的 `WeaselServer.exe`。

当前用户的输入法加载位置已经指向这个目录。语言栏里不再列出旧的「专注输入法」。已经打开的 ChatGPT、Chrome、Edge、微信、Cursor 仍映射着切换前加载的 DLL，需要这些程序自己重新启动后才会换成新客户端。

开机项里的 `WeaselServer` 是带引号的 `"C:\Program Files\XiaozhuIME\WeaselServer.exe"`。机器级 32/64 位客户端和 `WeaselRoot` 都指向小住目录。当前只有这一个服务进程。还没有注销或重启，下次登录尚未验证。

## 安装

在小住目录或解压后的测试包里执行。提权被取消时，脚本退出码是 1，并写明安装未完成。

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\install.ps1
```

测试包是 `dist\XiaozhuIME-test.zip`。它自带 `runtime`，不依赖开发机路径。许可证见 `LICENSE.txt`（GNU GPL v3）。

`install-user.ps1` 已停用。不要再用它补做半套安装。

## 回退

管理员执行 `rollback.ps1`。它回到本机的官方 Weasel，不重新启用专注输入法，也不用旧备份覆盖个人词库。备份位置写在 `%LOCALAPPDATA%\XiaozhuIME\last-backup.txt`。不要用固定日期的旧目录覆盖正在使用的词库。

旧版安装脚本默认不再注册 libime 或自研 TSF。只有明确要回到旧入口时，才给那些脚本加 `-AllowLegacy`，或给 `一键更新.cmd` 设置 `ALLOW_LEGACY=1`。

本目录的记录见 `docs/本轮记录.md`。那是开发记录，不是独立验收通过。
