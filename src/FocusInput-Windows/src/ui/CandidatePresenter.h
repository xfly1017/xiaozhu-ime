// src/ui/CandidatePresenter.h — 引擎 ⇄ UI 的桥（TSF 接入预留层）
//
// 定位（任务书 §5）
// --------------------
// 这是「引擎状态」与「UI 表现」之间**唯一**的转换点，也是未来接入
// TSF 的接口预留：
//
//   EngineSession ──Snapshot()──▶ EngineSnapshot ──▶ CandidateListViewModel
//        ▲                                          │
//        └────────── hostCallback.OnCommit() ───────┘
//
// 设计要点
// --------
// 1. **不依赖 TSF**：本文件不 include msctf.h。未来 TSF 层只需实现
//    IHostCallback，把 commit 交给 ITfContext 即可，无需改动本文件。
// 2. **不借用引擎内存**：Snapshot() 内部把 RimeCandidate 的借用指针
//    深拷贝成 std::wstring，UI 拿到的都是自有数据。
// 3. **Commit 走抽象接口**：宿主通过 IHostCallback 接收上屏文本，
//    presenter 不关心是谁在接收（demo 是编辑框，TSF 是 ITfContext）。
//
// 未来 TSF 接入时需要补齐的映射（任务书 §5 清单）：
//   · 输入光标位置更新→ CaretProvider（用 ITfContext 的 GetTextExt）
//   · 目标窗口变化         → FocusChangeHandler（ITfContextOwner::OnSetFocus）
//   · Composition 更新     → ITfComposition（StartComposition/SetText）
//   · Commit 通知          → IHostCallback::OnCommit（**已预留**）
//   · TSF 编辑会话         → FocusEditSession（**G1 已实现**）
//   · UI Element 接口      → 评估 ITfCandidateListUIElement 与本窗口的关系
//     （微软文档说明 TSF 自带候选 UI；本项目自绘窗口是为了品牌与隐私，
//      届时需决定「自绘」还是「委托系统 UIElement」）
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_UI_CANDIDATE_PRESENTER_H_
#define FOCUS_UI_CANDIDATE_PRESENTER_H_

#include <functional>
#include <string>

#include "engine/EngineAdapter.h"
#include "ui/CandidateListViewModel.h"

namespace focus {

// 宿主回调：把「上屏」「组合串变化」「光标需求」交给宿主处理。
// 由宿主（demo / 未来的 TSF 层）实现，presenter 不关心细节。
class IHostCallback {
 public:
  virtual ~IHostCallback() = default;

  // 上屏文本（已 UTF-16）。宿主负责插入到目标。
  virtual void OnCommit(const std::wstring& text) = 0;

  // 候选/组合串发生变化。宿主据此显示或隐藏候选窗。
  virtual void OnCompositionChanged() = 0;

  // 候选窗消失（无组合串、输入取消、焦点丢失）。
  virtual void OnCandidateWindowClosed() = 0;
};

// 引擎快照构建器（无状态）。
class EngineSnapshotBuilder {
 public:
  // 从真实会话读取并深拷贝。**必须**在会话有效时调用。
  static EngineSnapshot Build(EngineSession& session);

  // 从 CandidateList 补充分页信息（Build 内部已做，这里供测试复用）。
  static void FillPaging(const CandidateList& list, EngineSnapshot* out);
};

// 演示用的lambda 回调（避免测试代码重复写子类）。
class LambdaHostCallback : public IHostCallback {
 public:
  using CommitFn = std::function<void(const std::wstring&)>;
  using VoidFn = std::function<void()>;

  explicit LambdaHostCallback(CommitFn on_commit = nullptr,
                              VoidFn on_changed = nullptr,
                              VoidFn on_closed = nullptr)
      : on_commit_(std::move(on_commit)),
        on_changed_(std::move(on_changed)),
        on_closed_(std::move(on_closed)) {}

  void OnCommit(const std::wstring& text) override {
    if (on_commit_) on_commit_(text);
  }
  void OnCompositionChanged() override {
    if (on_changed_) on_changed_();
  }
  void OnCandidateWindowClosed() override {
    if (on_closed_) on_closed_();
  }

 private:
  CommitFn on_commit_;
  VoidFn on_changed_;
  VoidFn on_closed_;
};

// 把会话状态同步到 ViewModel，并发出宿主回调。
//
// 返回 true 表示「有内容需要显示」，false 表示应该隐藏候选窗。
bool SyncViewModel(EngineSession& session, CandidateListViewModel* model,
                   IHostCallback* host);

}  // namespace focus

#endif  // FOCUS_UI_CANDIDATE_PRESENTER_H_