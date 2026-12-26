# 专注输入法 Windows 版 — 架构设计

旧版自研 TSF 资料，限历史复现。安装、注册与回退命令不适用于 XiaozhuIME。现役见[运行指南](docs/CURRENT_RUNTIME.md)。

> 历史快照（2026-10-17）：本文记录当时的验证与方案，不代表当前共享核心版本。现役架构、构建、安装与验收状态见 `README.md` 和 `docs/CURRENT_RUNTIME.md`。

版本：0.1.0（G1 阶段）
最后更新：2026-10-17

---

## 1. 技术栈与选型依据

| 层 | 选型 | 依据 |
| --- | --- | --- |
| 输入核心 | **librime 1.17.0**（源码自行构建） | BSD-3-Clause + 全传递依赖宽松；不从源码构建则无法控制插件注入 |
| 系统接口 | **Microsoft TSF** | Windows 10/11 官方输入法标准；UWP/Electron/Chrome/VS Code 全兼容 |
| 前端语言 | **C++17 / MSVC 14.44 (x64)** | 本机 VS 2022 Build Tools 17.14.37710 |
| 构建 | **CMake ≥3.24** | VS 内置版本；无 Ninja 依赖 |
| 候选 UI | 自研 Win32 窗口（DIP 感知） | 避免复制 GPL 前端（Weasel/PIME）代码 |

### 1.1 为什么不用 Weasel / Fcitx / PIME 作为前端

全部是 GPL-3.0，与「自有代码闭源商业发布」直接冲突。可读公开设计文档，不复制代码。
自研 TSF 前端的成本主要是 COM 样板代码，而 TSF 本身有微软官方文档和 sample。

## 2. 分层架构

```
┌───────────────────────────────────────────────────────────────────┐
│  src/tsf/          TSF 前端（COM 宿主层）                          │
│  ├─ FocusTextInputProcessor   ITfTextInputProcessor 实现            │
│  ├─ FocusLanguageProfile      ITfLanguageProfile                  │
│  ├─ FocusThreadMgrEventSink   ITfThreadMgrEventSink              │
│  ├─ FocusComposition          ITfCompositionSink 状态机           │
│  ├─ FocusContext              ITfContext / ITfInputContext 交互   │
│  ├─ FocusKeyEventSink         ITfKeyEventSink 键盘事件            │
│  └─ FocusRegister             ITfMgr / COM 注册逻辑（非注册动作）   │
├───────────────────────────────────────────────────────────────────┤
│  src/engine/       librime 封装（唯一允许调用 librime 的地方）        │
│  ├─ RimeEngineAdapter   引擎/会话生命周期、schema 切换              │
│  ├─ RimeSession         单会话封装，线程安全边界                    │
│  ├─ CandidateList       候选数据结构（与 librime 类型隔离）         │
│  └─ KeyResult           按键结果模型                               │
├───────────────────────────────────────────────────────────────────┤
│  src/ui/           候选窗口（纯 Win32，无 TSF/librime 依赖）        │
│  ├─ CandidateWindow     DIP 感知、多显示器、焦点变化处理             │
│  └─ UiTheme             视觉规格（后续与 Android 统一品牌）         │
├───────────────────────────────────────────────────────────────────┤
│  src/dictionary/   词库导入与管理（不依赖引擎，可独立测试）           │
│  ├─ CsvDictionaryParser  CSV/TSV → 统一词条结构                    │
│  ├─ DictionaryEntry     词条模型（词/拼音/词频/来源层）             │
│  └─ DictCompiler        统一词条 → librime .dict.yaml             │
├───────────────────────────────────────────────────────────────────┤
│  src/config/       配置与路径管理                                   │
│  └─ AppPaths            系统数据 vs 用户数据分离                    │
├───────────────────────────────────────────────────────────────────┤
│  src/common/       日志、错误处理、通用工具                          │
│  ├─ Logger              **日志禁止记录用户输入文本**（编译期强制）    │
│  └─ Result              无异常设计的错误传播                        │
├───────────────────────────────────────────────────────────────────┤
│  librime 1.17.0 (rime.dll)                                          │
│  └─ Boost / glog / LevelDB / yaml-cpp / marisa / OpenCC            │
└───────────────────────────────────────────────────────────────────┘
```

### 2.1 关键设计约束

1. **TSF 层不得直接调用 librime。** 全部经 `RimeEngineAdapter`。这样引擎可替换、TSF 可单测。
2. **UI 层不得依赖 TSF 或 librime 类型。** 只接收 `CandidateList`（自有结构）。便于独立测试与将来做 UI 重写。
3. **librime 调用全部收敛到单一会话对象**，且由 TSF 线程串行访问。当前阶段不实现多会话并发，
   因为 TSF 的 ITfContext 生命周期已提供同步边界；并发需求出现时再引入锁。
4. **日志隐私红线**：`FOCUS_ENABLE_LOGGING` 编译期宏；`src/common/Logger.h` 内置断言式约束，
   禁止任何把用户按键文本传给日志的接口（见该文件的 `LogKey` 只接受按键码不接受字符）。
5. **系统数据 / 用户数据分离**：安装目录 `resources/` vs `%APPDATA%\FocusInput\`。

## 3. TSF 实现要点

### 3.1 必须实现的 COM 接口

| 接口 | 作用 | 优先级 |
| --- | --- | --- |
| `ITfTextInputProcessor` | 核心输入处理，`ActivateEx` / `Deactivate` / `ProcessKey` | P0 |
| `ITfThreadMgrEventSink` | 焦点切换时响应（键盘失活、上下文销毁） | P0 |
| `ITfCompositionSink` | 组合态开始/变化/结束 | P0 |
| `ITfKeyEventSink` | 前台接收按键（需 `ITfKeystrokeMgr` 注册） | P1 |
| `ITfLanguageProfile` | 语言档案（CLSID + profile） | P0 |
| `ITfDisplayAttributeProvider` | 组合文本下划线 | P2 |
| `ITfContextOwnerCompositionSink` | 编辑器侧组合通知 | P2 |

### 3.2 输入事件映射（G3 前实现）

| 按键 | 行为 |
| --- | --- |
| A-Z | 追加拼音 |
| Backspace | 删除组合串末字符；空则退出组合 |
| Space | 上屏当前选中候选；无组合则输入空格 |
| Enter | 确认并上屏 |
| 1-9 | 选择对应序号候选 |
| `-` / `=` | 上下翻页（Windows 习惯） |
| `;` / `'` | 中英文切换 |
| Esc | 取消组合 |
| `Ctrl+Space` | 中英文切换（系统级习惯） |

具体映射以 `src/tsf/FocusKeyMap.h` 为单一事实源，便于调整与测试。

### 3.3 COM 注册（**本阶段不执行**）

- CLSID、Text Service Descriptor (GUID_TSUI_CLSID) 定义在 `src/tsf/FocusGuids.h`
- `tools/focus-register/` 提供注册/卸载工具源码
- **注册需写 HKCU/HKLM 并调用 `ITfInputProcessorProfileMgr::RegisterProfile`，
  属系统级变更。G2 阶段在获得明确许可前只编译工具，不执行。**

## 4. librime 封装边界

`RimeEngineAdapter` 对外暴露（不泄漏 librime 类型）：

```cpp
class RimeEngineAdapter {
 public:
  static Result<RimeEngineAdapter> Create(const EngineConfig&);
  Result<void> Initialize();
  void Shutdown();                       // 幂等

  Result<std::unique_ptr<RimeSession>> CreateSession();
  Result<void> SetSchemaList(...);      // 输入方案切换
  std::vector<SchemaInfo> AvailableSchemas();
};

class RimeSession {
 public:
  Result<KeyResult> ProcessKey(int keycode, bool ctrl, bool shift, bool alt);
  CandidateList Candidates() const;
  void Commit();                        // 上屏
  void SelectCandidate(size_t index);
  void CancelComposition();
  CompositionState State() const;
};
```

生命周期：`Initialize` → 任意 `CreateSession` → `Shutdown`（会释放所有 session）。
librime 的全局单例特性要求 `Shutdown` 在进程退出或引擎重载时被调用，否则用户数据可能未落盘。

## 5. 词库体系

```
resources/dictionary/           系统数据（更新可覆盖）
├─ aosp_pinyin.dict.yaml        Apache-2.0，与 Android 同一 blob
├─ LICENSE, NOTICE
└─ packs/                       专业词库包（可启停）
   └─ guqin/  guqin.dict.yaml + LICENSE

%APPDATA%\FocusInput\           用户数据（更新永不覆盖）
├─ userdb/                      librime 用户词典
├─ custom/                      用户导入的 CSV/TSV
└─ config/                      用户 schema 覆盖
```

专业词库包需支持独立启用/禁用/更新/卸载（G5）。每包自带 LICENSE/NOTICE。

## 6. 目录结构

```
FocusInput-Windows/
├─ CMakeLists.txt              顶层
├─ cmake/                      工具链与配置模块
├─ src/
│  ├─ common/  config/  dictionary/  engine/  tsf/  ui/
├─ third_party/                经审核依赖（librime 源码放这里）
├─ tests/                      单元测试
├─ tools/                      注册/卸载/诊断工具
├─ scripts/                    构建脚本、许可证采集、schema 合规扫描
├─ docs/                       技术文档
├─ licenses/                   第三方许可证全文 + THIRD_PARTY_NOTICES
└─ resources/                  系统数据（词典、schema、图标）
```

## 7. 安全与隐私

| 要求 | 落地方式 |
| --- | --- |
| 默认离线 | 无任何网络代码；语音不在本阶段范围 |
| 日志不含输入文本 | `src/common/Logger.h` 的 `LogKey()` 只接受整数键码 |
| 不记录密码 | 未来实现时需检测 `ITfContext` 的 protected-data 标志并跳过记录 |
| 不上传词库 | 无网络栈，无遥测 |
| 安装包校验 | G6 阶段对词典/配置做 SHA-256 校验 |
| 不做隐蔽采集 | 代码审查项，见 TEST_PLAN.md |

## 8. 阶段与门禁

| 门禁 | 内容 | 当前状态 |
| --- | --- | --- |
| G0 | 源码与许可证审计 | ✅ 完成（见 LICENSE_AUDIT.md） |
| G1 | 独立工程可编译 | 🔄 进行中 |
| G2 | TSF 最小服务注册/切换/卸载 | 待 G1 通过，且**需用户许可后才执行注册** |
| G3 | librime 接入，记事本基本中文输入 | 待 G2 |
| G4 | 候选窗口 + 常见应用兼容 | 待 G3 |
| G5 | 词库导入 + 跨平台资源验证 | 待 G4 |
| G6 | 安装包 + 稳定性 + 发布审计 | 待 G5 |

每个门禁产出：本阶段修改文件、核心实现、构建结果、实际运行测试、未通过项、已知风险、前置条件、回滚方法。
