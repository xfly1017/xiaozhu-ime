# 专注输入法（Windows）

2026-12-17 核对。Windows 使用小住版 Weasel。华为默认 co.heyin.focusime 1.0.6-rc1，独立九键 0.15 另行配对。1.0.5 为 libime 归档。 [构建与验证](../../docs/android-rime-trial.md) · [跨端同步](../../docs/rime-shell-plan.md) GET/PUT /ime/sync/v1/rime-learning 对应独立表 rime_learning，勿与 libime 的 mature_learning 混用。

先读[运行与复测](docs/CURRENT_RUNTIME.md)、[架构决定](docs/ARCHITECTURE_DECISION.md)和[定制地图](docs/WEASEL_CUSTOMIZATION_MAP.md)。旧版一键更新已默认停用。2026-12-16 雾凇候选窗复用 src/ui，PgDn 与 ↓ 展开并下移一行，PgUp 与 ↑ 上移一行，返回首行收起。后台词库同步子进程用 XIAOZHU_BACKGROUND_SYNC=1 静默运行。完整重建与回退仍待演练。

## 历史资料 · 自研 TSF

旧版自研 TSF 资料，限历史复现。安装、注册与回退命令不适用于 XiaozhuIME。现役见[运行指南](docs/CURRENT_RUNTIME.md)。

Windows x64/x86 成熟版于 2026-11-09 加入中文模式网址输入，该版本现为回退目标。现役版本与验收范围见[运行指南](docs/CURRENT_RUNTIME.md)，长拼音修复见[性能说明](docs/candidate-performance.md)。

2026-11-03已修复成熟桥接遗漏VE_UE兼容配置造成lue/nue无法正常召回略/虐等字；覆盖、剩余词典缺口及验证范围见D:/XiaozhuIME/src/FocusInput-Core/docs/mature-spelling-coverage.md。

核对：2026-11-03。Android 1.0.5/versionCode6、Windows x64/x86正式包及成熟词库共享服务已更新。普通拼音共用libime编辑图基线、成熟词典/模型和学习合并实现；手机九键与电脑全键盘入口分别维护。共享词语与规范读音，不保证不同输入歧义、上下文和本机历史下的排序一致。 四处COM、TSF/桥接/管理哈希和新建双架构宿主通过，具体应用逐项验收。现役版本仅维护于[运行指南](docs/CURRENT_RUNTIME.md)，共享规则见[协议](../../docs/mature-learning-sync-v1.md)。

## 旧版使用与安装状态

中文模式下，空组合按 `.` 输出「。」。拼音未选词时，按 `.` 进入原文输入，可继续键入 `xiaomi.com` 并按回车上屏。要输入「小米。」，先按空格选词，再按句点。退格删回原始拼音可恢复候选。

通过Win+Space选择“专注输入法”。默认输入法已设置为该正式档案。版本目录和根目录x64兼容入口均须更新；仅刷新ctfmon或重启应用不保证修复遗漏入口。保存工作后重开，并按运行指南核对实际构建及桥接；不强制结束用户应用。

精确DLL路径、学习目录和故障检查见[现役运行指南](docs/CURRENT_RUNTIME.md)，安装证据和首次失败见[迁移记录](docs/mature-production-rollout.md)。x64/x86四处COM注册及27/28个安装文件哈希通过，两架构基础81项、旧Core兼容6项、成熟专项、COM和最后一次真实TSF宿主通过。首轮x64首句曾多出ASCII 2，复测通过但未定因；微信、ChatGPT、WPS长期使用及DPI/多屏仍待验收。

## 代码与数据边界

TSF和Win32候选界面由本工程维护；公共类型为 `EngineAdapter` 和 `EngineSession`，现役实现编译 `MobileEngineAdapter.cpp`。字母拼音、纠错和保守中英混输经`MatureSession`动态C ABI调用libime；底层数字、算式和数字＋拼音保留原Core路径，Windows无组合数字已直通宿主，不再自动进入这些组合。普通中文候选隐藏原码和纠错后缀，最多六项词组后接单字，支持部分选择与撤销。

成熟学习沿用`%APPDATA%/FocusInput/mature-test-v1/mature-local/learning.snapshot`；目录名为兼容旧数据保留，不代表仍安装测试档案。旧 Core 学习未迁入。2026-11-08 两端停用旧词库跨端同步并清除本机旧数据；现役账号仅同步成熟词库及加密知识库，配对排障见运行指南。同目录words.sync、learning-device.id与learning.lock支持新词共享、删除版本和新宿主保存前重读合并；共享状态与历史快照不是跨文件事务，旧宿主不遵守新锁。旧学习迁移、可见跳过反馈和知识词索引未接入成熟候选。既有同步任务、知识下载、文件快传及剪贴板后台继续独立运行，不能以后台正常证明成熟候选已消费同步数据。

## 旧版构建、验证与更新

现有工程、Git布局和构建保持独立。环境为Windows、VS2022/MSVC、CMake/Ninja；原生libime运行库分别用隔离Clang64/MinGW32构建。构建从源码取得运行库的前提和命令见[构建指南](docs/BUILD.md)。不支持空机器直接运行一条命令完成所有依赖准备。

```text
python -X utf8 scripts/build_mature_adapter.py --tsf --production
python -X utf8 scripts/build_mature_adapter.py --tsf --production --x86
python -X utf8 scripts/verify_mature_production.py
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/install_mature_production.ps1
```

双架构安装需要Windows管理员授权，成功后核对注册、哈希和新建宿主实际加载。当前安装采用上述双架构脚本。原`一键更新.cmd`仍以x64为主，未串联x86；不得以其成功宣称两架构已同步升级。staged/x86构建脚本都显式启用成熟内核及正式身份，强制clean-first，不能恢复仅增量编译。

## 管理与外部分发

Windows 文本剪贴板和快传由独立后台承载。当前用户已配置登录启动项 XiaozhuClipboard。手机到电脑粘贴已验证，检查和恢复见[剪贴板运行指南](../../docs/clipboard-sync-v1.md)。

用户已接受libime动态库及相关内核源码履约方案，产品代码保持独立；授权不扩展到AGPL JS/WASM或其他未核实依赖。现为本机安装，外部分发材料尚有缺口、未上传源码，见[分发边界](docs/mature-distribution-policy.md)。2026-10-17的librime审计不能作为现役许可结论。rime-trial 另引入 librime 1.18.0、rime-ice（GPL-3.0-only）与九键插件（GPL-3.0），2026-12-09 用户已放开这条边界用于本机试验；上述分发政策只覆盖 libime 路线，尚未覆盖 rime，对外发布前须单独审。

激活同步初始化约一秒的阻塞已测，首次候选及展开逐帧性能仍待定位。`FOCUS_TSF_PERF=1`默认关闭，诊断方式见[性能排查](docs/candidate-performance.md)。

## 文档入口

| 内容 | 权威文档 |
| --- | --- |
| 安装与运行 | [CURRENT_RUNTIME](docs/CURRENT_RUNTIME.md) |
| 架构与调用 | [ARCHITECTURE](docs/ARCHITECTURE.md) |
| 构建与回滚 | [BUILD](docs/BUILD.md)、[迁移证据](docs/mature-production-rollout.md) |
| x86/WPS边界 | [X86_TSF](docs/X86_TSF.md) |
| 候选定位 | [CANDIDATE_PLACEMENT](docs/CANDIDATE_PLACEMENT.md) |
| 回归清单 | [input-regression-contract](../../docs/input-regression-contract.md) |
| 跨工程交接 | [HANDOFF](../../archive/zhulife-20261216/HANDOFF.md) |

日常维护从上表的现役指南进入。根目录的旧架构、构建和 G3 验收文件是历史快照。旧 librime 架构集中见[历史归档](docs/history/architecture-librime-20261026.md)。
