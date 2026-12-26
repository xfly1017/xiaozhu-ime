# FocusInput 核心与成熟内核工具

2026-12-17 核对。Windows 使用小住版 Weasel。华为默认 co.heyin.focusime 1.0.6-rc1，独立九键 0.15 另行配对。1.0.5 为 libime 归档。 [构建与验证](../../docs/android-rime-trial.md) · [跨端同步](../../docs/rime-shell-plan.md)

2026-12-03：升级隔离验证与剩余项见[升级机制](docs/libime-upgrade-mechanism.md)。隔离APK依赖闭包已补齐；九键稳定读音补丁仅在隔离x64验证，未进Android包。生成／staging脚本变化后旧基线check应失败，不能直接重写清单当作验收。

2026-11-07 成熟编辑图的 `SegmentGraph::check` 已消除重复节点遍历，Windows x64/x86 已部署；输入和性能证据见[候选性能](docs/candidate-performance.md)。Android NineKey 生成副本及安装包尚未同步此修改。

2026-11-03已修复成熟桥接遗漏VE_UE兼容配置造成lue/nue无法正常召回略/虐等字；覆盖、剩余词典缺口及验证范围见D:/XiaozhuIME/src/FocusInput-Core/docs/mature-spelling-coverage.md。
核对：2026-11-03。Android 1.0.5/versionCode6、Windows x64/x86正式包及成熟词库共享服务已更新。普通拼音共用libime编辑图基线、成熟词典/模型和学习合并实现；手机九键与电脑全键盘入口分别维护。共享词语与规范读音，不保证不同输入歧义、上下文和本机历史下的排序一致。

本工程维护原Core兼容能力、成熟C ABI桥接、NineKey生成和共享词库实现。普通拼音学习见[共享v1](../../docs/mature-learning-sync-v1.md)。旧Core及旧libime历史保留本机作用，不自动迁入共享；知识词、跳过反馈和完整模型同步未接入。Windows数字/算式/数字拼音仍走原Core FullKeyboard。

现役入口：[Windows](../FocusInput-Windows/docs/CURRENT_RUNTIME.md)、[Android1.0.5](../Zhu-IME/docs/android-1.0.5-mature-sync.md)。

## 原Core接口与规则

`CandidatesForMode(raw, limit, context, InputMode)`和C `focus_core_query_mode(handle, code, limit, context, mode)`：0为FullKeyboard，1为NineKey。Android原Core保留入口显式NineKey；Windows原Core兼容查询用FullKeyboard。无模式旧接口、预编辑、分段、学习校验与Kotlin回退尚未全部模式化。

原Core提供AOSP/Jieba/共享增补词表、有限全拼纠错、多词前段/完整接续、消费尾码、学习与可见跳过反馈。普通列表最多六项词组后接单字；无可信整句保留有效前段，不靠机械拼接填满。内部纠错label不能直接展示。个人纠错替换保留原sentence_path，不把所有纠错强行标为完整句。

这些原Core规则及42.6MB模型不自动作用于两端成熟普通拼音；具体见[能力边界](docs/input-features.md)、[纠错](docs/fallback-correction.md)、[解码连续性](docs/decoder-prefix-continuity.md)、[质量与反馈](docs/candidate-quality-and-feedback.md)和[性能](docs/candidate-performance.md)。

## 数据与原Core验证

人工增补唯一源为data/shared_words.tsv，自动增补为data/jieba_supplement.tsv；资源同步仍用于原Core及Windows兼容资源，不能称为更新成熟sc.dict。运行：

```text
python ../FocusInput-Windows/scripts/sync-shared-lexicon.py --android-root ../Zhu-IME
python tools/check_client_dictionaries.py
```

原Core CTest使用已配置目录；2026-11-02验证目录为build-correction-continuity。旧build目录存在CMake版本混用，不将环境失败写成代码失败。修改src/include后验证Core、Android及Windows兼容路径；不得把旧Core测试通过当作成熟内核全部能力通过。

## 成熟内核构建与授权

源码桥接在tools/mature_native；修改后的上游库在build/mature-engine-baseline/libime-edit-graph，x64/x86共用该源码树及成熟资产。x64使用build_mature_native.py --edit-graph，x86使用prepare_mature_toolchain.py --x86及build_mature_x86.py。完整依赖前提、客户端构建及安装见[Windows构建指南](../FocusInput-Windows/docs/BUILD.md)。

用户于2026-11-02接受动态DLL＋相关内核源码履约、产品代码独立的方案；不扩展到AGPL JS/WASM、未知词表授权或对外上传。源码归档与发行材料尚未闭环，见[分发边界](../FocusInput-Windows/docs/mature-distribution-policy.md)。

docs/mature-*是分阶段研究与接口证据；其中当时“未接入、未安装、仅x64”的描述不能覆盖现役指南。共享词库及新宿主保存前合并已实现；语义自然度、旧学习迁移及真实应用稳定性仍需独立验收。

Android生成顺序为tools/prepare_mature_ninekey.py → tools/configure_android_mature.py → 构建focus_mature_android → tools/stage_android_mature_product.py；重新生成会改写CMake目标，必须重新配置。只读基线、隔离重放和升级边界见[libime升级机制](docs/libime-upgrade-mechanism.md)。检查命令是`python -X utf8 tools/verify_libime_baseline.py check`，不匹配时退出码为1。公共learning_store.h/bridge.cpp改动后运行tools/test_mature_learning_sync.py、tools/test_mature_learning_capacity.py、tools/test_mature_phonetics.py、tools/test_android_mature_learning.py，并核对Windows双架构和Android。

共享词表容量治理（2026-12-01）：准入只收基础词典没有的短词，超过4音节整句不登记；满上限时新增词返回Deferred而不抛异常，已有词计数照常保存；到达上限时把“计数≤1且（>4音节或基础词典已有）”的行移入本机words.quarantine-v1。规则与回滚见[共享协议](../../docs/mature-learning-sync-v1.md)。
