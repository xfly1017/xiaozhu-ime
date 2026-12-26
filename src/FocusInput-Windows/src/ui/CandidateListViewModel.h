// src/ui/CandidateListViewModel.h — 候选窗视图模型（与 Win32 / librime 完全隔离）
//
// 定位（任务书 §2）
// --------------------
// 这是 UI 的**唯一**数据来源。它：
//   · 不 include任何 windows.h，也不 include 任何 librime 头文件
//   · 只持有 UTF-16 字符串与整数，绝不持有 RimeContext / RimeCandidate*
//   · 由宿主（TSF 或 demo）用「引擎快照」填充
//
// 为什么需要它
// ------------
// librime 的 RimeCandidate::text 是**指向引擎内部缓冲的借用指针**，
// 引擎下一步调用就可能失效。若 UI 直接持有它，跨一帧就可能读到野指针。
// ViewModel 的职责就是把「借用」变成「拥有」：填充时深拷贝成 std::wstring。
//
// 索引语义（任务书明确要求区分）
// ------------------------------
//   global_index : 候选在整个候选列表中的序号（0-based，跨页连续）
//   page_index   : 候选在**当前页**内的位置（0-based）
//   display_index: **展示序号**（1-based，供用户按数字键；0 = 不展示）
// 三者含义不同，历史上曾混用导致选错候选，故在此显式建模。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_UI_CANDIDATE_LIST_VIEW_MODEL_H_
#define FOCUS_UI_CANDIDATE_LIST_VIEW_MODEL_H_

#include <cstdint>
#include <string>
#include <vector>

namespace focus {

// 会话状态（决定候选窗是否显示）。
enum class SessionState : int {
  kIdle = 0,      // 无组合串 → 窗口应隐藏
  kComposing,     // 有组合串，候选窗显示
  kCommitted,     // 刚上屏，等待宿主确认
};

// 视图模型用的一条候选（**全部是自有拷贝**，不借用引擎内存）。
struct CandidateViewItem {
  std::wstring text;       // 候选文本
  std::wstring comment;    // 注释，可为空

  uint32_t global_index = 0;   // 跨页连续序号（0-based）
  uint32_t page_index = 0;     // 当前页内位置（0-based）
  // 展示序号（1-based）。
  // 约定：0 表示「宿主未指定」，ViewModel 会按页内位置自动补 1..9；
  //若确实**不想展示**（例如超出一页的候选），请显式置
  //       display_assigned = false并把 display_index 保持 0。
  uint32_t display_index = 0;

  // 宿主是否已显式指定 display_index。
  // true → ViewModel 不再自动补号，display_index==0 就是「不展示」。
  bool display_assigned = false;

  bool selectable = true;      // 是否可被选中
};

// 引擎状态快照 —— 宿主从 EngineSession 取数据后填充到这里。
// 这样 ViewModel 的单元测试可以完全用假数据驱动（明确标记为 UI 测试）。
struct EngineSnapshot {
  std::wstring composition;         // 当前组合串（preedit）
  std::wstring commit_text;         // 本次待上屏文本（空 = 无）
  std::vector<CandidateViewItem> candidates;  // 当前页候选
  uint32_t page_index = 0;          // 当前页（0-based）
  uint32_t page_size = 0;           // 每页条数
  uint32_t total_count = 0;         // 候选总数
  bool is_last_page = true;
  bool has_commit = false;
  std::wstring schema_id;           // 当前 schema（诊断用）
};

class CandidateListViewModel {
 public:
  CandidateListViewModel() = default;

  // ---- 数据更新 -------------------------------------------------------

  // 用引擎快照重填。**深拷贝**所有字符串（保证 UI 不借用引擎内存）。
  void UpdateFromSnapshot(const EngineSnapshot& snapshot);

  // 清空（取消输入 / 焦点丢失时调用）。
  void Clear();

  // ---- 状态查询 -------------------------------------------------------

  SessionState state() const { return state_; }
  bool visible() const { return state_ == SessionState::kComposing; }
  const std::wstring& composition() const { return composition_; }

  // 本次操作产生的待上屏文本（取出后由宿主消费）。
  const std::wstring& pending_commit() const { return pending_commit_; }
  bool has_pending_commit() const { return !pending_commit_.empty(); }
  // 宿主消费后调用，避免重复上屏。
  void ConsumeCommit() { pending_commit_.clear(); }

  // schema id 统一用 UTF-16（与其它 UI 文本一致）
  const std::wstring& schema_id() const { return schema_id_; }

  // ---- 候选访问 -------------------------------------------------------

  const std::vector<CandidateViewItem>& items() const { return items_; }
  size_t size() const { return items_.size(); }
  bool empty() const { return items_.empty(); }

  const CandidateViewItem* At(size_t page_index) const {
    return page_index < items_.size() ? &items_[page_index] : nullptr;
  }

  // 按展示序号（1-based）查。找不到返回 nullptr。
  const CandidateViewItem* ByDisplayIndex(uint32_t display) const {
    if (display == 0) return nullptr;
    for (const auto& it : items_) {
      if (it.display_index == display) return &it;
    }
    return nullptr;
  }

  // 按跨页全局序号查。找不到返回 nullptr。
  const CandidateViewItem* ByGlobalIndex(uint32_t global) const {
    for (const auto& it : items_) {
      if (it.global_index == global) return &it;
    }
    return nullptr;
  }

  // ---- 分页 -----------------------------------------------------------

  uint32_t page_index() const { return page_index_; }
  uint32_t page_size() const { return page_size_; }
  uint32_t page_count() const {
    return page_size_ == 0 ? 0 : (total_count_ + page_size_ - 1) / page_size_;
  }
  uint32_t total_count() const { return total_count_; }
  bool has_next_page() const { return page_index_ + 1 < page_count(); }
  bool has_prev_page() const { return page_index_ > 0; }
  // 「1/3」形式的页码文本，供 UI 直接显示。
  std::wstring PageIndicator() const;

  // ---- 高亮 -----------------------------------------------------------

  // 当前高亮的**页内**位置（0-based）。无候选时为 0。
  uint32_t highlighted_page_index() const { return highlighted_; }
  const CandidateViewItem* Highlighted() const { return At(highlighted_); }

  // 设置高亮。越界自动夹到合法范围；返回是否发生变化。
  bool SetHighlighted(uint32_t page_index);
  // 移动高亮（delta 可为负）。返回是否成功移动。
  bool MoveHighlight(int delta);
  // 高亮循环（上下键到底时回到另一端）。返回是否移动。
  bool CycleHighlight(int delta);
  // 越界环绕（数字键快速切换时用）。
  bool WrapHighlightTo(uint32_t page_index);

  // ---- 派生信息 -------------------------------------------------------

  // 「1」或空串 —— 高亮候选的展示序号，UI 用来画数字角标。
  std::wstring HighlightedDisplayLabel() const;

  // 诊断摘要（不含用户输入内容之外的可读状态；不含候选文本）。
  std::string DebugSummary() const;

 private:
  void RecomputeDerived();

  SessionState state_ = SessionState::kIdle;
  std::wstring composition_;
  std::wstring pending_commit_;
  std::wstring schema_id_;   // UTF-16，与其它 UI 文本一致
  std::vector<CandidateViewItem> items_;
  uint32_t page_index_ = 0;
  uint32_t page_size_ = 0;
  uint32_t total_count_ = 0;
  uint32_t highlighted_ = 0;
};

}  // namespace focus

#endif  // FOCUS_UI_CANDIDATE_LIST_VIEW_MODEL_H_