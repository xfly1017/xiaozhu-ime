// tsf/FocusTextInputProcessor.h — TSF 前端
//
// ⚠️ 架构依据（已对照 Windows SDK 10.0.26100.0\um\msctf.h 逐条核实）：
//
//   ITfTextInputProcessor    → Activate(ITfThreadMgr*, TfClientId) / Deactivate()
//   ITfTextInputProcessorEx  → ActivateEx(ITfThreadMgr*, TfClientId, DWORD)
//   ITfKeyEventSink          → OnSetFocus / OnTestKeyDown / OnTestKeyUp /
//                              OnKeyDown / OnKeyUp / OnPreservedKey
//
//   重要：ProcessKey **不是** ITfTextInputProcessor 的方法。真实按键入口是
//   ITfKeyEventSink，须经 ITfKeystrokeMgr::AdviseKeyEventSink 注册后由系统回调。
//   许多第三方 TSF 示例把 ProcessKey 写进 TIP，属于旧 IDL 残留写法，本项目不采用。
//
//   本 SDK 中不存在 ITfTextInputProcessor2；按键处理一律走 ITfKeyEventSink。
//
// ⚠️ 本文件不执行任何注册。注册需用户明确许可（G2 门禁）。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_TSF_FOCUS_TEXT_INPUT_PROCESSOR_H_
#define FOCUS_TSF_FOCUS_TEXT_INPUT_PROCESSOR_H_

// msctf.h 会 include windows.h / ole2.h；WIN32_LEAN_AND_MEAN 会屏蔽 TSF 所需接口。
#ifdef WIN32_LEAN_AND_MEAN
#undef WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <msctf.h>

#include <atomic>
#include <memory>
#include <string>

#include "common/Result.h"
#include "engine/EngineAdapter.h"
// CaretPositioner.h：定位诊断结构（CaretDiagnostics / CaretTally）。
// 值成员需要完整类型，不能用前置声明。
#include "tsf/CaretPositioner.h"
#include "tsf/FocusEditSession.h"
#include "tsf/FocusKeyMap.h"
#include "tsf/FocusLangBar.h"
#include "ui/CandidateWindow.h"

namespace focus {

// 组合状态机。
enum class CompositionState : int {
  kIdle = 0,
  kComposing,
};

class FocusTextInputProcessor
    : public ITfTextInputProcessorEx,
      public ITfKeyEventSink,
      public ITfThreadMgrEventSink,
      public ITfCompositionSink,
      public ITfTextLayoutSink,
      public ICandidateWindowSink,
      public ILangBarSink {
 public:
  FocusTextInputProcessor();
  ~FocusTextInputProcessor();

  // ---- IUnknown ----
  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
  STDMETHODIMP_(ULONG) AddRef() override;
  STDMETHODIMP_(ULONG) Release() override;

  // ---- ITfTextInputProcessor ----
  STDMETHODIMP Activate(ITfThreadMgr* ptim, TfClientId tid) override;
  STDMETHODIMP Deactivate() override;

  // ---- ITfTextInputProcessorEx ----
  STDMETHODIMP ActivateEx(ITfThreadMgr* ptim, TfClientId tid,
                          DWORD dwFlags) override;

  // ---- ITfKeyEventSink（真实按键入口）----
  STDMETHODIMP OnSetFocus(BOOL fForeground) override;
  STDMETHODIMP OnTestKeyDown(ITfContext* pic, WPARAM wp, LPARAM lp,
                             BOOL* pfEaten) override;
  STDMETHODIMP OnTestKeyUp(ITfContext* pic, WPARAM wp, LPARAM lp,
                           BOOL* pfEaten) override;
  STDMETHODIMP OnKeyDown(ITfContext* pic, WPARAM wp, LPARAM lp,
                         BOOL* pfEaten) override;
  STDMETHODIMP OnKeyUp(ITfContext* pic, WPARAM wp, LPARAM lp,
                       BOOL* pfEaten) override;
  STDMETHODIMP OnPreservedKey(ITfContext* pic, REFGUID rguid,
                              BOOL* pfEaten) override;

  // ---- ITfThreadMgrEventSink ----
  STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr* pdim) override;
  STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr* pdim) override;
  STDMETHODIMP OnSetFocus(ITfDocumentMgr* pdimFocus,
                          ITfDocumentMgr* pdimPrevFocus) override;
  STDMETHODIMP OnPushContext(ITfContext* pic) override;
  STDMETHODIMP OnPopContext(ITfContext* pic) override;

  STDMETHODIMP OnLayoutChange(ITfContext* context, TfLayoutCode code,
                              ITfContextView* view) override;

  // ---- ITfCompositionSink ----
  STDMETHODIMP OnCompositionTerminated(TfEditCookie ecWrite,
                                       ITfComposition* pComposition) override;

  void OnCandidatePicked(uint32_t page_index) override;
  void OnPageRequested(bool next) override;
  void OnSettingsRequested() override;

  // ---- ILangBarSink（任务栏「中/英」条目）----
  void OnLangBarToggleMode() override;
  void OnLangBarContextMenu(POINT screen_point) override;
  void OnLangBarMenuCommand(unsigned id) override;

  // ---- 诊断接口（供测试与 focus-diagnose 使用）----
  CompositionState state() const {
    return state_.load(std::memory_order_relaxed);
  }
  uint32_t key_events() const {
    return key_events_.load(std::memory_order_relaxed);
  }
  uint32_t eaten_keys() const {
    return eaten_keys_.load(std::memory_order_relaxed);
  }
  uint32_t errors() const { return errors_.load(std::memory_order_relaxed); }
  bool engine_ready() const { return session_ != nullptr; }
  bool composition_active() const { return composition_ != nullptr; }
  bool ascii_mode() const { return ascii_mode_; }

 private:
  HRESULT SetupEngine();
  HRESULT RegisterSinks(ITfThreadMgr* ptim);
  void UnregisterSinks();
  HRESULT DoKey(ITfContext* context, WPARAM wp, LPARAM lp, BOOL* pfEaten);
  // 「中/英」右键菜单的命令分发。
  void HandleMenuCommand(unsigned command);
  // 「这个意图的键，引擎**现在**会不会真的吃」。OnTestKeyDown 与 OnKeyDown
  // 必须用同一个判断，否则键会被吞掉（Backspace 失效的根因，见 .cpp 实现处注释）。
  bool EngineWillHandle(KeyIntent intent) const;
  HRESULT InsertText(ITfContext* context, const std::wstring& text);

  // ---- 组合态（ITfComposition）----
  //
  // 三者都必须在编辑会话内执行，且都要求 context 仍然有效。
  // 拼音串「进入文档」靠 UpdateComposition；上屏/取消靠后两者。
  HRESULT UpdateComposition(ITfContext* context, const std::wstring& text);
  HRESULT FinishComposition(ITfContext* context, const std::wstring& text);
  void CancelComposition(ITfContext* context);
  void ReleaseComposition();
  // 宿主提交失败后的收尾：引擎侧已回滚学习并把组合重建起来时，把文档里的
  // 组合也恢复成同样的文本，用户可以直接重试；引擎没恢复就退回空闲态，
  // 不能停在「组合态」把后续按键吃掉。
  void RestoreAfterFailedCommit(ITfContext* context);

  void ToggleAsciiMode(ITfContext* context);
  // 把中/英模式同步到 TSF 的转换模式 compartment —— 任务栏那个「中/英」
  // 格子就是读这个值画的（微软拼音/微信输入法同一机制）。
  void UpdateConversionCompartment();
  void ResetComposition(ITfContext* context);
  void SyncCandidates(ITfContext* context);
  // 返回 false 表示已判定"锚点失效、窗口应收起"，调用方不要再 SyncVisibility。
  bool PositionCandidateWindow(ITfContext* context);
  // 把一次定位诊断写成日志（原因码 + 决策 + 原始 HRESULT）。
  // 与定位本身解耦：Resolver 只产出数据，写日志是宿主的事。
  void LogCaretDiagnostics(const CaretDiagnostics& d);
  // 到期（30 秒）落一行定位结果累计。force=true 用于进程/线程收尾时补写。
  // 绝不改变定位决策，只读诊断数据。
  void FlushCaretTallyIfDue(bool force);
  void RememberContext(ITfContext* context);
  DWORD layout_cookie_ = TF_INVALID_COOKIE;
  uint64_t pending_layout_generation_ = 0;
  // 组合状态跃迁时推进版本号：已发出的编辑请求据此判断自己是否过期。
  uint64_t BumpGeneration();
  // 收起候选窗并记录原因（不留残窗的单一出口）。
  void HideCandidates(const char* reason);

  long ref_count_ = 1;
  TfClientId client_id_ = 0;
  DWORD cookie_thread_mgr_ = 0;
  DWORD cookie_key_event_ = 0;

  std::atomic<CompositionState> state_{CompositionState::kIdle};
  std::atomic<uint32_t> key_events_{0};
  std::atomic<uint32_t> eaten_keys_{0};
  std::atomic<uint32_t> errors_{0};

  ITfThreadMgr* thread_mgr_ = nullptr;
  ITfContext* active_context_ = nullptr;
  // 当前组合对象。由 StartComposition 返回并持有一次引用。
  ITfComposition* composition_ = nullptr;
  std::shared_ptr<EngineAdapter> engine_;
  std::unique_ptr<EngineSession> session_;
  bool engine_attempted_ = false;
  // 引擎初始化失败后的冷却重试：0 表示未尝试过。
  ULONGLONG engine_attempt_ms_ = 0;
  int engine_attempts_ = 0;
  // 单按 Shift 切中英：按下时置位，期间出现任何其它键则清除。
  bool shift_pressed_ = false;
  bool ascii_mode_ = false;
  bool probe_test_key_seen_ = false;
  unsigned last_learning_scope_state_ = ~0u;
  bool probe_key_down_seen_ = false;
  CandidateListViewModel candidate_model_;
  CandidateWindow candidate_window_;
  // 定位结果累计（L2 统计）。每个处理器一份，互不加锁；
  // 同一宿主的多个线程各写一行，分析脚本按 pid 求和即可。
  CaretTally caret_tally_;
  ULONGLONG caret_tally_ms_ = 0;
  // 组合态版本号。每次建立/提交/取消/重置组合都推进一格；编辑请求发出时
  // 记下当前值，执行时不一致就放弃写入（见 tsf/FocusEditSession.h）。
  std::shared_ptr<EditSessionGeneration> generation_ =
      std::make_shared<EditSessionGeneration>();
  // 任务栏语言栏条目（中/英 + 设置）。系统只为**当前活动 TIP** 画这些条目，
  // 所以每个宿主进程各注册一份不会在任务栏叠出多个。
  //
  // ⚠️ 语言栏条目是 **per-thread** 资源（ITfLangBarItemMgr 属于线程），
  //    所以按处理器持有是正确的 —— 和托盘图标不是一类东西。
  LangBarHost lang_bar_;
};

}  // namespace focus

#endif  // FOCUS_TSF_FOCUS_TEXT_INPUT_PROCESSOR_H_
