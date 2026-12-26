# 专注输入法 Android

九键预览回退由相邻 ZhuLife 的 `trial/bridge.cc` 实现。实装版本见[构建与验收](../../docs/android-rime-trial.md)，跨端复制见[剪贴板运行指南](../../docs/clipboard-sync-v1.md)。

2026-12-17 核对。Windows 使用小住版 Weasel。华为默认 co.heyin.focusime 1.0.6-rc1，独立九键 0.15 另行配对。1.0.5 为 libime 归档。 [构建与验证](../../docs/android-rime-trial.md) · [跨端同步](../../docs/rime-shell-plan.md) GET/PUT /ime/sync/v1/rime-learning 对应独立表 rime_learning，勿与 libime 的 mature_learning 混用。

2026-11-20 华为 JER-AN10 已安装九键候选按需读取版。GHI 连按两次可在同源探针首批候选中召回「刚刚」。真机验收范围见 [候选性能指南](docs/ime-performance.md)。

2026-11-08 展开候选首行点击修正已覆盖安装到华为，首行选词、分段续选和滚动已实机通过。详见 [性能与候选记录](docs/ime-performance.md)。

切到数字键盘后，按数字直接上屏。中文九键的数字键用于输入拼音和生成候选。

2026-11-03已修复成熟桥接遗漏VE_UE兼容配置造成lue/nue无法正常召回略/虐等字；覆盖、剩余词典缺口及验证范围见D:/XiaozhuIME/src/FocusInput-Core/docs/mature-spelling-coverage.md。
核对：2026-11-03。Android 1.0.5/versionCode6、Windows x64/x86正式包及成熟词库共享服务已更新。普通拼音共用libime编辑图基线、成熟词典/模型和学习合并实现；手机九键与电脑全键盘入口分别维护。共享词语与规范读音，不保证不同输入歧义、上下文和本机历史下的排序一致。

2026-11-03手机候选展开已改为ListView可见行复用并覆盖安装1.0.5/versionCode6，安装APK哈希核对一致；62项单测及debug构建通过。候选变化仍全量测宽和计算行边界，逐帧性能仍待实机验收。

现役安装与验证见[1.0.5运行说明](docs/android-1.0.5-mature-sync.md)，共享规则见[协议](../../docs/mature-learning-sync-v1.md)。旧Core学习、知识词和跳过反馈未迁入成熟普通拼音。

文件快传：管理页进入「文件快传」，首次需扫码关联电脑。同一局域网内可选在线设备发送文件；本机文件页只列本机文件。`ImeTransferService` 由输入法或管理页绑定，与输入法共用一个进程，不显示前台服务常驻通知；默认自动接收，可在文件页开启逐次确认。接收依赖绑定存续，未启动输入法、非默认输入法及厂商长期休眠后的可达性尚未保证；不再注册开机启动接收服务。三端协议及验收见 `D:/XiaozhuIME/docs/quick-transfer-v1.md`。

独立 Android 项目，来源于 Zhu 1.1 的输入法实现（源提交 `9ce33b79`）。

- 包名：`co.heyin.focusime`，可与“专注生活”及旧 1.1 测试包共存。
- 构建：`gradlew.bat :app:assembleRelease`。APK 位于 `app/build/outputs/apk/release/`。
- 当前 release 用 Android debug 签名，仅供本机测试；正式发布前需配置独立正式签名。
- 旧 1.1 包的私有收藏和学习记录不会自动迁移。学习记录及词库可通过原包“输入法备份”导出 JSON 后导入本包。
- 收藏文字保存在本包本地。原 Zhu 记事数据库未复制到本项目。
- 原Core路径的已学习输入习惯参与其基础候选，不作为独立词库显示；导入的“百法”等知识词库在备份页单独启停。
- 启动页保留 1.1 输入法管理页的绿色启用区、状态、试写区与词库入口，使用独立 Android 宿主实现。
- 语音识别仍调用原有独立网关，接口与配额见源项目 `docs/IME_VOICE_TEST.md`。
- 曾有“选中文字后点指令”的未确认实验。2026-10-25 已移除按钮、识别调用及相关探针和原生库；历史记录见 `docs/command-core-probe.md`。
- 输入响应与候选生成的实现、资源再生和验证方法见 `docs/ime-performance.md`。
- 普通九键、确认音节经MatureInputCore JNI调用同源libime NineKey；原Core和知识读音索引保留于相邻仓库 `D:\XiaozhuIME\src\FocusInput-Core`；构建前需要保留该目录。核心未就绪时用 Kotlin 冷启动预览及完整词典回退；核心先于 Kotlin 词典就绪时也可先显示核心候选。知识词库索引仍依赖 Kotlin 词典的汉字读音。原Core资源仍需一致性校验；两端成熟普通拼音共用libime基线及成熟资产，但不同键盘歧义和本机上下文下不保证排序一致。
- 分段选词会先暂存已选文字，删除键优先退回上一次选词；空格完成剩余候选并整句上屏，回车提交当前预编辑。旧版 Windows 曾接入同一流程，新版需复验，仍需在重开的真实应用中与本端逐项对照。
- AOSP、Jieba 词表与 Windows 打包内容经 `../FocusInput-Core/tools/check_client_dictionaries.py` 验证一致。可编辑增补词条统一放在 `../FocusInput-Core/data/shared_words.tsv`，运行 Windows 工程 `scripts/sync-shared-lexicon.py` 生成两端资源，然后重生 Android 预览资源。
- 跨设备账号通过扫码配对。现役客户端仅同步成熟词库及加密知识文档；旧词库同步已停用，华为本机旧学习和账号缓存已清除。历史服务端设备快照仍保留。协议见 [成熟词库共享](../../docs/mature-learning-sync-v1.md)。
- 原Core曾修复九键学习跨全拼复用时的读音核对，相关正反例保留在Core测试；该历史探针不作为新成熟共享链路的验收证据。
- 输入法、手机小注同学和未来电脑端的职责及目录组织建议见 `docs/xiaozhu-ecosystem-plan.md`；该文档是规划，尚未迁移工程或实现文件指令。
