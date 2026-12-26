# 开发路线图

> 历史快照（2026-10-17）：本文记录当时的验证与方案，不代表当前共享核心版本。现役架构、构建、安装与验收状态见 `README.md` 和 `docs/CURRENT_RUNTIME.md`。

最后更新：2026-10-17

---

## 门禁状态

| 门禁 | 内容 | 状态 | 证据 |
|---|---|---|---|
| **G0** | 源码与许可证审计 | ✅ **完成** | `LICENSE_AUDIT.md`、`ANDROID_INTEGRATION.md` |
| **G1** | 独立工程可编译 | ✅ **完成** | `BUILD.md`、`ACCEPTANCE_REPORT.md` |
| G2 | TSF 注册/切换/卸载 | ⛔ **阻塞：需用户许可** | 工具已编译，仅只读验证过 |
| G3 | librime 接入 + 记事本中文输入 | ⬜ 未开始 | — |
| G4 | 候选窗口 + 跨应用兼容 | ⬜ 未开始 | — |
| G5 | 词库导入 + 跨平台资源验证 | ⬜ 未开始 | — |
| G6 | 安装包 + 稳定性 + 发布审计 | ⬜ 未开始 | — |

## G0 结论摘要

- librime 1.17.0 = BSD-3-Clause，全部传递依赖（Boost/glog/LevelDB/yaml-cpp/marisa/OpenCC）为宽松许可
- **未发现 GPL/AGPL**，闭源商业分发可行
- 唯一真风险：**rime-prelude 是 LGPL-3.0**，已通过「自建 schema + 构建期闸门」隔离
- Android 端 1.1.88 **已无 librime**（任务书假设需修正），唯一共享资产是 AOSP 词典（Apache-2.0）

## G1 结论摘要

- 工程位于 `D:\code\FocusInput-Windows`，独立 CMake/MSVC 工程，不依赖 Android 工程
- 从零构建成功：6 个库 + 2 个可执行产物
- 单元测试 24/24 通过
- 未执行任何输入法注册，未修改系统

## G2 前置条件（阻塞项）

⚠️ **需要用户明确许可**才能执行以下操作：

1. 运行 `focus-register.exe install`（写 HKCU 注册表 + 调用 `ITfInputProcessorProfiles`）
2. 在系统「语言和区域」中添加输入法
3. 可能需要重启文本服务或注销重登

**不含管理员权限**：工具默认只注册到 HKCU（当前用户）。

### 建议的第一步

先执行只读命令确认现状（安全，不改系统）：

```bash
./build/bin/focus-register.exe status
./build/bin/focus-register.exe --dry-run
```

实测输出（2026-10-17）：

```
=== 专注输入法注册状态（只读查询）===
DLL 路径      : D:\code\FocusInput-Windows\build\bin\focus_tsf.dll
CLSID         : 7F3A1C42-9B5E-4D18-9A2F-6C8D1E4B7735
注册状态      : 未注册
DLL 是否存在  : 是
```

## G3 前置条件

1. **librime 实际编译链接**（当前是桩模式）
   - `scripts/fetch-rime.sh` 拉取 1.17.0
   - 准备 Boost ≥1.83 源码树
   - `scripts/build.sh --with-rime --test`
2. 候选获取与选择逻辑实现（当前 `RimeSession` 各方法返回空）
3. 上屏文本回填到 `InsertText`
4. 记事本实测（`TEST_PLAN.md` §3.1 的 12 项）

### 技术难点预判

| 难点 | 说明 | 对策 |
|---|---|---|
| Boost 依赖 | librime 需 Boost 源码树，体积大 | 用 `install-boost.bat`，缓存到 `third_party/` 外 |
| librime API 适配 | `RimeApi` 函数签名需逐一对照 `rime_api.h` | 封装层已隔离，改动只在 `RimeEngineAdapter.cpp` |
| 候选刷新时机 | 需在会话空闲后取候选，避免阻塞按键 | 参照 Android 端的后台队列 + 修订号机制 |
| 词典部署 | AOSP 词典是 dict YAML，需 librime 部署编译 | 首次启动跑 Deploy，产物落在用户 `build/` |

## G4 计划

- 候选窗口接线（当前 `CandidateWindow` 独立可用但未与 TSF 连接）
- TSF 显示属性（下划线/预编辑）
- 多显示器 + DPI 实测
- 跨应用矩阵（记事本/Word/VS Code/Chrome/Edge）
- 崩溃恢复与注册表清理

## G5 计划

- CSV/TSV 导入链路（解析器已就位，缺导入器与编译为 librime 词典）
- 三层词库机制（基础/专业/私人）
- 古琴词库自建（7 个多字术语 AOSP 全缺）
- 跨平台词条一致性验证（与 Android 共用 CSV/TSV）
- 明确记录：词条可识别 ≠ 候选顺序相同

## G6 计划

- 安装包（注册 + 卸载 + 升级保留用户数据）
- 完整依赖清单扫描（**不得沿用 G0 报告**，须扫最终产物）
- OpenCC 词典数据分发细则确认
- 正式签名与发布渠道

## 工程约定

1. **TSF 层不得直接调用 librime**，一律经 `RimeEngineAdapter`
2. **UI 层不得依赖 TSF 或 librime 类型**
3. **日志不得记录用户输入文本**（`Logger::LogKeyEvent` 只接受键码）
4. **系统数据与用户数据分离**（安装目录 `resources/` vs `%APPDATA%\FocusInput\`）
5. 依赖版本变更须同步更新 `DEPENDENCIES.md` 与 `LICENSE_AUDIT.md`
6. **不得用单元测试替代真实输入法测试**

## 回滚

各阶段均为增量，回滚方式见 `ACCEPTANCE_REPORT.md` 第 7 节。
本工程未修改系统，回滚不涉及注册表或输入法状态。
