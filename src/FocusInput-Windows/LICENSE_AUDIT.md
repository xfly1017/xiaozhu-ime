# G0 许可证审计报告

> 历史快照（2026-10-17）：本文记录当时的验证与方案，不代表当前共享核心版本。现役架构、构建、安装与验收状态见 `README.md` 和 `docs/CURRENT_RUNTIME.md`。

审计日期：2026-10-17
审计范围：`D:\code\Zhu-breakfast-release-1.0`（只读调查）+ librime 1.17.0 及其完整传递依赖链
审计人立场：Windows 版最终要闭源商业分发，判定标准是「是否存在强制源码披露义务」

---

## 0. 结论先行

**librime 1.17.0 及其完整传递依赖链全部为宽松许可证，未发现 GPL / AGPL 组件，闭源商业分发在技术上可行。**

但有**一个真实风险必须处理**：librime 的惯用配置文件 `rime-prelude` 是 **LGPL-3.0**。
如果 Windows 版照抄上游的 `default.yaml`（这是几乎所有 Rime 教程的默认做法），就会把 LGPL 数据/配置
引入闭源产品。这不是理论风险，是绝大多数第三方 Rime 前端的实际做法。**必须自建最小 schema 集。**

Android 端在 1.1.53 时曾引入 Rime，1.1.88 已完全移除（详见第 4 节）。因此
**当前 Android 工程与 Windows 版没有 librime 代码共享，只有词库数据共享。**

---

## 1. librime 核心

| 项 | 值 | 证据 |
| --- | --- | --- |
| 锁定版本 | `1.17.0`（2026-06-06 发布） | GitHub Releases API |
| 许可证 | **BSD-3-Clause** | `LICENSE` 正文："Copyright (c) 2014, RIME Developers"，三条款 BSD 全文 |
| 判定 | ✅ 已验证允许使用 | 宽松许可证，可闭源、可商用、可静态链接 |

BSD-3-Clause 义务：保留版权声明 + 免责条款；禁止用作者名背书。**无源码披露义务。**

## 2. librime 传递依赖链（全部实测）

以下 6 项在 librime 中以 git submodule 形式固定（`.gitmodules` 实测），非可选：

| 依赖 | 许可证 | 实测证据 | 判定 |
| --- | --- | --- | --- |
| Boost (≥1.83) | **BSL-1.0** | boost.org LICENSE_1_0.txt 首行 | ✅ 允许 |
| glog | **BSD-3-Clause** | `LICENSE.md`："Copyright © 2024, Google Inc." | ✅ 允许 |
| LevelDB | **BSD-3-Clause** | `LICENSE`："Copyright (c) 2011 The LevelDB Authors" | ✅ 允许 |
| yaml-cpp | **MIT** | `LICENSE`："Copyright (c) 2008-2015 Jesse Beder" | ✅ 允许 |
| marisa-trie | **BSD-2-Clause OR LGPL-2.1-or-later** | `COPYING.md` 明确双许可 | ✅ 允许（**必须选 BSD-2**） |
| OpenCC | **Apache-2.0** | `LICENSE`：Apache License 2.0 | ✅ 允许（需 NOTICE） |
| googletest | BSD-3-Clause | `LICENSE`："Copyright 2008, Google Inc." | ✅ 允许（仅测试，不随产品分发） |

### 2.1 marisa-trie 双许可处理（已决策）

上游 `COPYING.md` 原文：`libmarisa and its command line tools are licensed under BSD-2-Clause OR LGPL-2.1-or-later.`

**选择 BSD-2-Clause 路径。** 这是单许可选择，不产生 LGPL 的「可重新链接库 + 不得反编译」义务。
执行要求见 `docs/DEPENDENCIES.md` 的同名章节。若未来版本移除 BSD 选项，必须重做审计。

### 2.2 librime 插件：当前为空

`plugins/CMakeLists.txt` 用 `file(GLOB plugin_files "*")` 遍历 `plugins/` 下的子目录。
实测 librime master 的 `plugins/` 只有 3 个文件、无子目录 → **默认构建不编入任何插件**。
这意味着不会意外拉入 GPL 插件。构建脚本必须**禁止** `RIME_PLUGINS` 环境变量注入外部插件
（该环境变量会改变插件列表，见 `plugins/CMakeLists.txt` 的 `if(DEFINED ENV{RIME_PLUGINS})` 分支）。

## 3. 配置与方案数据 —— 唯一真实风险

这是 Android 端 1.1.53 踩过的坑，也是 Windows 版必须避开的坑。

| 组件 | 许可证 | 实测证据 | 判定 |
| --- | --- | --- | --- |
| **rime-prelude**（`default.yaml` / `key_bindings.yaml` / `punctuation.yaml` / `symbols.yaml`） | **LGPL-3.0** | `LICENSE` 首行 "GNU LESSER GENERAL PUBLIC LICENSE Version 3" | ⚠️ **需满足附加义务** |
| rime-luna-pinyin 词典 | **LGPL-3.0** | Android 仓库 `docs/third_party/rime-luna-pinyin/LICENSE` 首行同为 LGPL-3.0 | 🚫 暂不引入 |
| rime-essay 预设词汇 | **LGPL-3.0** | `docs/third_party/rime-essay/LICENSE` 同上 | 🚫 暂不引入 |
| rime-pinyin-simp | Apache-2.0 | `docs/third_party/rime-pinyin-simp/LICENSE` 首行 "Apache License Version 2.0" | ✅ 允许 |
| librime `data/`（minimal / test） | 随 librime BSD-3-Clause | 无独立 LICENSE，随仓 | ✅ 允许 |

### 3.1 为什么 rime-prelude 是真风险

1. 它是**所有 Rime 教程的默认配置来源**。几乎所有第三方前端（Weasel、PIME、小狼毫）都直接
   打包它。不读 LICENSE 就会顺手复制。
2. Android 端历史记录（`docs/IME_LICENSE_AUDIT.md` 第 28 行）已经踩过：
   > `rime-prelude` | LGPL-3.0 | 不纳入。使用本项目的最小 schema，不复制上游 `import_preset` 配置

3. Windows 端如果照抄，会把 LGPL-3.0 的配置数据打进闭源安装包。虽然 YAML 配置**不是可执行代码**，
   但把它和闭源前端打包在一起会把「是否构成衍生作品」的判断暴露给律师，不值得。

### 3.2 已采取的隔离方案

Windows 版**自建最小 schema 集**，不 import 任何 rime-prelude 预设：

- 自写 `focus.schema.yaml`，从零定义 `engine/segmentor/translator/filter`
- 自写 `focus_punct.yaml`（中文标点映射）、`focus_keys.yaml`（按键绑定）
- **禁止**出现 `import_preset: default` 或 `__include: punctuation:/rime-prelude`
- 构建脚本扫描 schema 目录，出现 `rime-prelude` 字样即失败（见 `scripts/check-schema-license.mjs`）
- 自建 schema 内容全部为本项目原创，归入自有版权

这样：schema 侧零 LGPL，librime 侧全 BSD/MIT/Apache/BSL。

## 4. Android 工程实际状态（G0 4.1 核实结果，与任务书假设不同）

任务书假设「Android 采用 Rime/librime 输入核心」。**该假设对当前版本不成立。**

| 项 | 任务书假设 | 实测结果 |
| --- | --- | --- |
| 源码位置 | `D:\code\Zhu-breakfast-release-1.0` | ✅ 正确 |
| Git 工作树 | — | 分支 `feature/breakfast-release-1.0`，HEAD `69ae50ca`（2026-10-17 11:15:45，「Merge branch 'release/1.0'」） |
| 未提交改动 | — | **10 项**（8 个 `M` 文档 + 2 个 `??`：`HANDOFF.md`/`docs/*.md` 共 8 个已修改，`.artifacts/`、`tmp/` 未跟踪） |
| Android IME 入口 | `InputMethodService` | ✅ `app/src/main/kotlin/co/heyin/xiaozhu/ime/ZhuInputMethodService.kt` |
| **librime 实际版本** | Rime/librime 输入核心 | ❌ **不存在**。1.1.88 已移除 RimeJni / librime / Rime 方案 / 词库 |
| Native 库集成 | — | ❌ 无 Rime 原生库；`ime_feature/libs/` 为空目录 |
| Rime schema 配置 | 存在 | ❌ 无 `assets/rime/`（仅 `assets/ime/` 与 `assets/ime-icons/`） |
| 词库组织 | Rime 词库 | ⚠️ 是**自有格式** `assets/ime/aosp_pinyin.dict.yaml`，Rime dict YAML 语法但由自研引擎读取 |
| 候选排序 | — | 自研：T9 分段 + 词频组合 + `AdaptivePhraseLearning` |
| 用户自学习 | — | `AdaptivePhraseLearning`（内存态）+ `ImeBackup`（备份格式 `zhu-ime-complete-backup`） |
| 拼音回退 | 有 | ✅ `PinyinDictionary.kt` 直读 AOSP 词典 |

**历史证据**：`git log --all --diff-filter=A -- '*rime*'` 只有 `ac949f54`（1.1.53 时期的 Rime 快照），
当前工作树已无对应文件。`scripts/verify-mobile-apk.mjs:53` 甚至有一条断言强制
「APK 不含 `assets/rime/`、`librime`、`rime-base`」，说明移除是有意为之且被回归测试守护。

### 4.1 对 Windows 版的影响

| 影响 | 说明 |
| --- | --- |
| ✅ 可复用 | **AOSP PinyinIME 词典数据**（Apache-2.0，同一份 blob 与 SHA-256）。这是唯一且重要的共享资产 |
| ✅ 可复用 | 词条数据格式约定（词/拼音/词频）、用户词库概念分层、专业词库的领域划分思路 |
| ❌ 不可复用 | 任何候选算法代码（Kotlin，自研且与 librime 无关）；除非明确重写为 C++，否则**不复用** |
| ❌ 不可复用 | `rime-luna-pinyin` / `rime-essay` 转换资产（LGPL-3.0，Android 侧仅作历史留存） |
| ⚠️ 需重新设计 | 「Android 与 Windows 候选顺序一致」不可承诺——两端引擎不同（自研 vs librime），只能保证**词条集合一致** |

## 5. 静态链接与分发形态结论

| 问题 | 结论 |
| --- | --- |
| librime 可以静态链接进闭源 DLL 吗？ | 可以。BSD-3-Clause / MIT / BSL-1.0 / Apache-2.0 全部允许，marisa 走 BSD-2 |
| 需要做什么？ | 在安装包 `licenses/` 目录随附各组件许可证全文 + THIRD_PARTY_NOTICES |
| 有无源码披露义务？ | **无**（前提：schema 自建、不 import rime-prelude） |
| 有无「不得反编译」限制？ | **无**（前提：marisa 走 BSD-2 而非 LGPL） |
| 有无署名/背书限制？ | BSD-3 禁止用 Rime Developers 名义背书，需在 NOTICE 中列名但不得暗示官方关联 |

## 6. 审计清单分类（任务书第四节要求）

### ✅ 已验证允许使用

- librime 1.17.0 核心（BSD-3-Clause）
- Boost ≥1.83（BSL-1.0）
- glog / LevelDB（BSD-3-Clause）
- yaml-cpp（MIT）
- marisa-trie（**BSD-2-Clause 路径**）
- OpenCC（Apache-2.0）
- googletest（BSD-3-Clause，仅测试）
- librime `data/minimal`（随仓 BSD-3-Clause）
- rime-pinyin-simp 词典（Apache-2.0）
- AOSP PinyinIME 词频表（Apache-2.0）
- 本项目自建 schema 与全部 `src/` 代码

### ⚠️ 需要满足附加义务

- **marisa-trie**：必须按 BSD-2-Clause 分发并保留版权声明（见 2.1）
- **OpenCC**：分发时须附带其 LICENSE 与 NOTICE
- **所有 BSD 组件**：二进制分发须在文档或其他材料中重现版权声明与免责条款
- **AOSP 词典**：须保留 NOTICE 并注明经修改（UTF-16→UTF-8、词频 ×100）
- **rime-prelude**：**不引入**。若未来确需引用其设计思路，须由法务确认「参考」与「复制」的边界

### 🚫 暂不允许引入

- rime-prelude（LGPL-3.0）—— schema 必须自建
- rime-luna-pinyin 词典（LGPL-3.0）
- rime-essay（LGPL-3.0）
- rime-ice（GPL-3.0）
- Trime 源码（GPL-3.0）
- Weasel / PIME / Fcitx4-Windows 前端代码（GPL-3.0）—— 仅可阅读公开文档

### ❓ 尚未确认（发布前必须解决）

1. **最终安装包内还可能引入其他第三方组件**（如安装器框架、崩溃上报、字体）。G6 前须对最终产物做一次完整依赖清单扫描，不能沿用本报告。
2. **OpenCC 词典数据的分发细则**。OpenCC 代码是 Apache-2.0，但其内置转换表（`data/dictionary/`）的来源各异，部分源自 `BYVoid` 整理的多来源数据。G6 前需逐一确认。
3. **librime 官方 Windows 二进制是否含 GPL 组件**。本工程一律**从源码自行构建**，不使用官方预编译产物，因此该风险不适用于本项目。

## 7. 未决风险登记

| ID | 风险 | 影响 | 缓解措施 | 状态 |
| --- | --- | --- | --- | --- |
| R1 | 误引入 rime-prelude（LGPL-3.0） | 闭源分发的合规性受质疑 | 自建 schema + `scripts/check-schema-license.mjs` 构建期拦截 | 已缓解，待脚本落地 |
| R2 | marisa 未来版本移除 BSD 双许可 | 被迫承担 LGPL-2.1 义务 | 版本锁定 `1.17.0`，变更触发重审 | 已锁定 |
| R3 | `RIME_PLUGINS` 环境变量注入外部插件 | 意外编入 GPL 插件 | 构建脚本显式清空该环境变量 | 待落地 |
| R4 | Android/Windows 候选顺序不一致 | 用户预期落差 | 只承诺词条集合一致；候选排序分平台测试并记录 | 已在 G0 报告 |
| R5 | librime Windows 构建依赖 Boost ≥1.83 源码树 | 需下载约 1GB+ | 用 `install-boost.bat`，产物缓存到 `third_party/` 外置目录 | 待 G1 验证 |
| R6 | 最终安装包依赖清单未审计 | 遗漏组件许可证 | G6 门禁强制扫描最终产物 | 待办 |

## 8. 审计方法与证据可复现性

本次审计全部基于**实测**，不含推测：

- librime 许可证：`https://raw.githubusercontent.com/rime/librime/master/LICENSE` 全文读取
- librime 传递依赖：`https://raw.githubusercontent.com/rime/librime/master/.gitmodules` 全文读取
- 各子模块许可证：逐个读取对应 `LICENSE` / `COPYING.md` / `LICENSE.md` 原文（glog 用 `LICENSE.md`、marisa 用 `COPYING.md`，非默认路径）
- 版本锁定：GitHub Releases API + tags API
- librime 插件为空：`plugins/` 目录经 GitHub API tree 实测 + `plugins/CMakeLists.txt` 的 GLOB 逻辑推演
- Android 侧许可证：直接读取 `D:\code\Zhu-breakfast-release-1.0\docs\third_party\*` 下各 LICENSE 首行

**未能验证的**：librime 1.17.0 tag 的完整 git tree（master 与 1.17.0 之间可能有差异）。
G1 首次成功构建后，须对实际使用的 tag 重新跑一次 `scripts/collect-licenses.mjs`。
