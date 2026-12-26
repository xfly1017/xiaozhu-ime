# 小注输入法双端构建入口

[工作区说明](../../README.md) · [工程地图](../../docs/project-map.md)

- Windows 从 trial/build_weasel_local.cjs 构建服务端和 TSF，按[现役指南](../FocusInput-Windows/docs/CURRENT_RUNTIME.md)验证与回退。
- Android 从 trial/integrate.py 整合相邻 Zhu-IME。按[构建指南](../../docs/android-rime-trial.md)区分独立包与正式包身份。构建目录位于 .artifacts，长期修改写入源文件或整合脚本。
- 词库基线、加密交换、调度及实机验收见[双端运行指南](../../docs/rime-shell-plan.md)。
