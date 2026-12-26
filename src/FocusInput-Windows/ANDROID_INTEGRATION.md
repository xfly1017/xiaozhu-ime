# Android ↔ Windows 集成说明

> 历史快照（2026-10-17）：本文记录当时的验证与方案，不代表当前共享核心版本。现役架构、构建、安装与验收状态见 `README.md` 和 `docs/CURRENT_RUNTIME.md`。

审计日期：2026-10-17
Android 侧来源：`D:\code\Zhu-breakfast-release-1.0`，分支 `feature/breakfast-release-1.0`，HEAD `69ae50ca`
**本次审计全程只读，未修改 Android 工程任何文件。**

---

## 1. 一句话结论

Android 端当前（1.1.88）**不使用 librime**，用的是自研 Kotlin 候选引擎 + AOSP 词典。
因此 Windows 版的 librime 与 Android 端**没有共享引擎代码**，唯一能真正共享的是
**词库数据**（AOSP PinyinIME 65,105 词频表，Apache-2.0）。

这与任务书的初始假设不同，必须在架构决策中体现。

## 2. Android 端输入法架构（只读核实）

### 2.1 模块划分

```
app (基础模块, 包名 co.heyin.xiaozhu.v11)
├─ ime/ZhuInputMethodService.kt      InputMethodService 宿主
├─ ime/ZhuImeSession.kt             会话接口（宿主侧）
├─ ImeFavoritesBackend.kt           收藏后端
├─ ImeBackupActivity.kt             备份/恢复（格式 zhu-ime-complete-backup）
├─ ZhuImeApplication.kt             IME 进程 Application
└─ com/doubao/ime/app/ZhuFavoritesClient.java   收藏客户端（独立创作）

ime_feature (动态模块, com.android.dynamic-feature)
├─ ZhuImeSessionImpl.kt   (662 行)  输入状态/候选/上屏/剪贴板 + T9Candidates + AdaptivePhraseLearning
├─ ZhuKeyboardView.kt     (1148 行) 九宫/英文/数字/符号键盘 + PercentBoard
├─ PinyinDictionary.kt    (433 行)  读 AOSP 词典，字母与 T9 索引查询
├─ KeyboardSpec.kt        (348 行)  键盘统一规格
├─ ImeStreamingAsrClient.kt (188 行) 长按空格流式 ASR
├─ ImeKeyAction.kt        (57 行)
└─ KnowledgeLibrary.kt    (33 行)

assets/ime/aosp_pinyin.dict.yaml (1.4 MB, 65112 行)  ← 唯一可共享资产
assets/ime/LICENSE, assets/ime/NOTICE                ← Apache-2.0 随包
```

源码合计 2874 行 Kotlin + 单测。

### 2.2 词典格式（可直接复用到 Windows）

```yaml
# AOSP PinyinIME rawdict_utf16_65105_freq.txt; Apache-2.0.
---
name: aosp_pinyin
version: 1
sort: by_weight
...
鼥	ba	75
軷	ba	97
```

- 语法是 Rime dict YAML，**但由自研 `PinyinDictionary.kt` 解析，不是 librime**
- `sort: by_weight` + 整数字数（原始词频 ×100）
- 词频字典格式与 librime 的 dict 兼容，因此**同一份文件可同时被 Windows 端 librime 使用**

### 2.3 候选算法（Windows 端不复用）

1. `T9Candidates`：九宫拼音按键串分段
2. 词频组合排序 + 多词整句
3. `AdaptivePhraseLearning`：用户确认完整 T9 结果后记住个人短语
4. 后台单线程队列 + 修订号拦截过期结果
5. `ZhuImePerf`：按键或后台计算 ≥50ms 时写性能日志（**不记录原始输入**，隐私设计良好，Windows 端应沿用）

### 2.4 语音链路

长按空格 → `ImeStreamingAsrClient` → VoiceHub Lighthouse 独立匿名 ASR 网关 → 豆包。
Windows 端**不在本项目范围内**（第一阶段不做语音），但架构上预留接口。

## 3. 可复用 / 不可复用清单

### ✅ 可复用（数据层）

| 资产 | 路径 | 复用方式 |
| --- | --- | --- |
| AOSP 词典 | Android `assets/ime/aosp_pinyin.dict.yaml` | **直接复制**到 Windows `resources/dictionary/`，Apache-2.0 允许 |
| LICENSE / NOTICE | 同目录 | 一并复制，Windows 安装包须随附 |
| 校验信息 | `docs/third_party/aosp-pinyinime/README.md` | 复制 blob SHA 与 SHA-256 到 Windows 侧 `README`，双向可校验同一份数据 |
| 词频转换脚本 | Android `scripts/generate-ime-aosp-dictionary.py` | 可读、可重写；建议 Windows 侧独立实现一份（避免跨仓库运行时依赖） |

### ⚠️ 需重新设计

| 项 | 原因 |
| --- | --- |
| 用户词库格式 | Android 是自有备份格式 `zhu-ime-complete-backup`（Kotlin 私有）；Windows 需定义等价物。建议：**共同上游 CSV/TSV**，各自编译为本地格式 |
| 专业词库体系 | Android 端尚无成熟的专业词库目录结构；Windows 版先落地 CSV/TSV + 基础/专业/私人三层 |
| 云同步接口 | 本阶段不实现，仅预留接口形态 |

### ❌ 不复用

| 资产 | 原因 |
| --- | --- |
| 所有 Kotlin 候选算法 | 自研、与 librime 无关；跨语言移植会引入 GPL 风险（部分代码源自 `com.doubao.ime`，来源需单独审计） |
| `rime-luna-pinyin` / `rime-essay` | LGPL-3.0，Windows 闭源版禁止引入 |
| `assets/rime/`（历史） | 1.1.88 已移除，且含 LGPL 资产 |
| Android 键盘布局比例 | `KeyboardSpec.kt` 是 Android dp 体系；TSF 窗口用 DIP 需重做 |

## 4. 词库统一方案（G0 阶段设计，G5 实施）

```
                    ┌─────────────────────────┐
                    │  权威源：CSV/TSV 词条   │  ← 人工维护，可 diff，可评审
                    │  基础 / 专业 / 私人三层   │
                    └───────────┬─────────────┘
                                │
              ┌─────────────────┴─────────────────┐
              │                                   │
    generate-dict.py (Windows)          generate-ime-aosp-dictionary.py (Android)
              │                                   │
              ▼                                   ▼
    librime .dict.yaml 产物              自研引擎 aosp_pinyin.dict.yaml
              │                                   │
              ▼                                   ▼
    Windows 专注输入法                    Android 专注输入法
```

### 4.1 三层词库

| 层 | 内容 | 分发方式 | 许可证 |
| --- | --- | --- | --- |
| 基础词库 | 日常用语 | 随安装包 | Apache-2.0（AOSP 派生）+ 自有增补 |
| 专业词库 | 古琴、医学、法律等 | 独立数据包，可启停/更新/卸载 | 自有为主；引用外部词库须逐个审计 |
| 私人词库 | 用户姓名、术语、短语 | 用户数据目录，永不被更新覆盖 | 用户自有 |

### 4.2 古琴词库验证（G0 已做的基线检查）

任务书 §8.3 要求验证的 11 个词条，在 Android 现有 AOSP 词典中的实测覆盖：

| 词条 | AOSP 词典命中 | 说明 |
| --- | --- | --- |
| 勾 | 12 | ✅ |
| 挑 | 16 | ✅ |
| 抹 | 10 | ✅ |
| 剔 | 5 | ✅ |
| 七徽 | **0** | ❌ 需自建专业词库 |
| 泛音 | **0** | ❌ |
| 散音 | **0** | ❌ |
| 按音 | **0** | ❌ |
| 广陵散 | **0** | ❌ |
| 流水 | **0** | ❌ |
| 梅花三弄 | **0** | ❌ |

**结论**：单字存在，多字术语全部缺失。这正是「专业词库」层存在的意义——G5 必须自建
古琴词库，且要验证两端都能识别这 11 个词条。注意「词条可识别」≠「候选顺序相同」。

## 5. 用户数据分离原则（两端必须一致）

```
系统数据（随程序更新，可覆盖）        用户数据（永不覆盖）
├─ 基础词典                        ├─ 用户词典 userdb
├─ 专业词典                        ├─ 自学习词频
├─ schema 配置                     ├─ 私人词库
└─ 界面配置                        └─ 备份文件
```

Windows 侧落地为 `%APPDATA%\FocusInput\`（用户数据）与安装目录 `resources\`（系统数据）分离，
更新程序只替换后者。Android 侧对应 `files/` 与 `assets/` 的既有分离，本项目沿用同一原则。

## 6. 对任务书的修正建议

| 任务书假设 | 修正 |
| --- | --- |
| 「采用 Rime/librime 输入核心」（指 Android 现状） | Android 1.1.88 已移除 librime；**只有 Windows 端用 librime**，两端引擎异构 |
| 「与 Android 共享基础词库和输入方案」 | 词库可共享（同源 blob）；**输入方案不能共享**（Android 无 Rime schema），需各自维护并保持行为一致 |
| 「共享 Rime 输入方案」 | 若 Android 未来重新引入 Rime，则可共享 schema；当前不成立 |
| 「未来支持 Windows 和 Android 词库同步」 | 方向不变，但建议**以 CSV/TSV 为权威源 + 各自编译**，而非端到端直接同步编译产物 |

## 7. 只读保证

本次审计未对 `D:\code\Zhu-breakfast-release-1.0` 做任何写操作。
审计前后 `git status --porcelain | wc -l` 均为 **10**，与开始时一致。
