// engine/EngineAdapter.h — librime 封装层
//
// 唯一允许 include librime 头文件的地方（RimeEngineAdapter.cpp）。
// 本头文件**刻意不暴露任何 librime 类型**，让 TSF/UI 层只依赖自有结构。
//
// 生命周期契约：
//   Create → Initialize → CreateSession(N) → Shutdown
//   Shutdown 必须调用，否则用户词典不落盘。
//
// 线程约束：
//   librime session 非线程安全。本阶段由 TSF 单线程访问，不加锁。
//   若将来并发，必须在此处串行化，而非让调用方各自加锁。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_ENGINE_RIME_ENGINE_ADAPTER_H_
#define FOCUS_ENGINE_RIME_ENGINE_ADAPTER_H_

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "common/Result.h"
#include "engine/CandidateList.h"
#include "input/InputKey.h"
#include "engine/KeyResult.h"

namespace focus {

// 输入方案描述。
struct SchemaInfo {
  std::wstring id;
  std::wstring name;
};

// 引擎初始化配置。
struct EngineConfig {
  // 系统数据目录（只读）。必须是 librime 期望的布局：
  //   <app_dir>/default.yaml
  //   <app_dir>/<schema>.schema.yaml
  //   <app_dir>/<dict_name>.dict.yaml
  std::wstring app_dir;

  // 用户数据目录（可写）：userdb/ 与部署产物 build/
  std::wstring user_dir;

  // 初始输入方案 id；为空则用 schema_list 第一项。
  std::wstring initial_schema;

  bool enable_logging = false;  // 受 FOCUS_ENABLE_LOGGING 约束
  bool use_mature_core = false;
};

class EngineSession;

// 引擎适配器。librime 是进程级单例，故本类为单例语义。
class EngineAdapter {
 public:
  ~EngineAdapter();

  EngineAdapter(const EngineAdapter&) = delete;
  EngineAdapter& operator=(const EngineAdapter&) = delete;
  // Create 通过返回值交付，需移动构造。
  // 注意：必须在 .cpp 中定义（= default 会内联实例化 unique_ptr 析构，
  // 此时 Impl 尚未完整定义，触发 "can't delete an incomplete type"）。
  EngineAdapter(EngineAdapter&& other) noexcept;
  EngineAdapter& operator=(EngineAdapter&& other) noexcept;

  // 创建未初始化的适配器实例。不触碰 librime。
  static Result<EngineAdapter> Create(const EngineConfig& config);

  // 初始化 librime（setup + initialize + 可选 deploy）。
  // 重复调用返回 kAlreadyInitialized。
  Result<void> Initialize();

  // 释放引擎。幂等。
  void Shutdown();

  bool initialized() const;

  // 创建输入会话。会话由调用方独占持有。
  Result<std::unique_ptr<EngineSession>> CreateSession();

  // 可用输入方案（来自 schema_list.yaml）。
  std::vector<SchemaInfo> AvailableSchemas() const;

  // 全局：切换并部署指定 schema。id 为空表示第一项。
  Result<void> SelectSchema(const std::wstring& id);

  // 重新部署用户配置（应用设置后调用）。
  Result<void> Deploy();

  std::wstring SharedDataDir() const;
  std::wstring UserDataDir() const;

  // librime 版本字符串；未接入 librime 时返回空。
  static std::string LibraryVersion();

  // 本构建是否真的链接了 librime（区别于桩模式）。
  static bool HasRealEngine();

 private:
  EngineAdapter();
  struct Impl;
  std::unique_ptr<Impl> impl_;
  friend class EngineSession;
};

// 单个输入会话。所有按键在 TSF 线程上串行调用。
class EngineSession {
 public:
  ~EngineSession();

  EngineSession(const EngineSession&) = delete;
  EngineSession& operator=(const EngineSession&) = delete;

  // 传递一次按键。
  //   vkey 虚拟键码（VK_*）
  //   ctrl/shift/alt 修饰键
  // 返回引擎裁决；kCommit 时 commit_text 已填。
  Result<KeyResult> ProcessKey(unsigned int vkey, bool ctrl, bool shift,
                               bool alt);

  // 送入一个完整的输入事件（**新代码应统一用这个入口**）。
  //
  // 它能表达字符（primary_char）、扫描码、扩展位，因此可以正确处理
  // 「VK 与字母重叠」的歧义场景，也是未来 TSF 接入
  // （ITfKeyEventSink 的 lParam 携带扫描码）所需的形态。
  // 内部的键码转换全部委托 input/InputKey，不重复实现映射表。
  Result<KeyResult> ProcessInputKey(const InputKey& key);

  // 当前候选（自动读取当前页）。
  CandidateList Candidates(bool all = false) const;

  // 组合串是否非空。
  bool has_composition() const;
  bool is_literal_composition() const;

  // 当前组合串的预编辑文本（拼音）。
  std::wstring CompositionText() const;
  size_t CompositionCursor() const;

  // 选择当前页第 offset 个候选（0-based）并上屏。
  Result<std::wstring> SelectCandidate(size_t offset);
  void RecordCandidateFeedback(size_t offset, const std::vector<size_t>& skipped);
  Result<std::wstring> SelectVisibleCandidate(size_t offset, const std::vector<size_t>& skipped);

  // 按展示序号（1-based）选择候选并上屏。
  Result<std::wstring> SelectCandidateByIndex(size_t display_index);

  // 翻页。返回是否成功。
  bool NextPage();
  bool PrevPage();

  // 上屏当前选中候选（空格行为）。
  Result<std::wstring> Commit();
  // Acknowledge only after the host text transaction has completed.
  void AcknowledgeHostCommit(bool succeeded);

  // 取消组合。
  void CancelComposition();

  // 会话开关（ascii_mode / full_shape 等，名称与 librime option 一致）。
  // 引擎未接入或会话失效时是空操作。
  void SetOption(const char* name, bool value);
  bool GetOption(const char* name) const;

  // 会话是否仍有效。
  bool valid() const;

  // 诊断：当前输入方案 id。
  std::wstring SchemaId() const;

 private:
  friend class EngineAdapter;
  EngineSession();
  struct Impl;
  std::unique_ptr<Impl> impl_;

  // 原文组合（网址、邮箱等）的按键处理。只在 literal 非空时使用：
  // 此时文档里显示 literal，引擎侧组合保持不动，退格删回原始拼音即恢复候选。
  Result<KeyResult> ProcessLiteralKey(const InputKey& key,
                                      const KeyAnalysis& analysis);
};

}  // namespace focus

#endif  // FOCUS_ENGINE_RIME_ENGINE_ADAPTER_H_
