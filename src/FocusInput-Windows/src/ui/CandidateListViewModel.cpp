#include "ui/CandidateListViewModel.h"

#include <algorithm>
#include <cwchar>

namespace focus {

void CandidateListViewModel::UpdateFromSnapshot(
    const EngineSnapshot& snapshot) {
  // ⚠️ 深拷贝：snapshot 里的 string 可能来自引擎内部缓冲，
  //    这里 copy 成自有存储，UI 后续随便用多久都不失效。
  composition_ = snapshot.composition;
  schema_id_ = snapshot.schema_id;

  items_.clear();
  items_.reserve(snapshot.candidates.size());
  for (const auto& src : snapshot.candidates) {
    CandidateViewItem it;
    it.text = src.text;        // std::wstring赋值即深拷贝
    it.comment = src.comment;  //
    it.global_index = src.global_index;
    it.page_index = src.page_index;
    it.display_index = src.display_index;
    it.display_assigned = src.display_assigned;
    it.selectable = src.selectable;
    items_.push_back(std::move(it));
  }

  page_index_ = snapshot.page_index;
  page_size_ = snapshot.page_size;
  total_count_ = snapshot.total_count;

  // 待上屏文本
  pending_commit_.clear();
  if (snapshot.has_commit && !snapshot.commit_text.empty()) {
    pending_commit_ = snapshot.commit_text;
  }

  // 状态判定：**有组合串且有候选**才显示窗口。
  // 只剩 commit（组合串已清）是提交瞬间，窗口应隐藏。
  if (!composition_.empty() && !items_.empty()) {
    state_ = SessionState::kComposing;
  } else if (!pending_commit_.empty()) {
    state_ = SessionState::kCommitted;
  } else {
    state_ = SessionState::kIdle;
  }

  RecomputeDerived();
}

void CandidateListViewModel::Clear() {
  state_ = SessionState::kIdle;
  composition_.clear();
  pending_commit_.clear();
  schema_id_.clear();
  items_.clear();
  page_index_ = 0;
  page_size_ = 0;
  total_count_ = 0;
  highlighted_ = 0;
}

void CandidateListViewModel::RecomputeDerived() {
  // 高亮夹到合法范围。空列表时保持 0。
  if (items_.empty()) {
    highlighted_ = 0;
    return;
  }
  if (highlighted_ >= items_.size()) {
    highlighted_ = static_cast<uint32_t>(items_.size() - 1);
  }

  // 兜底：若快照未给 display_index，按页内位置补1-based 序号，
  // 否则数字键选词会失效。总数超过 9 时后面的不展示（与主流输入法一致）。
  for (size_t i = 0; i < items_.size(); ++i) {
    // ⚠️ 只给「宿主未指定」的补号；宿主显式置 0 表示「不展示」，
    //    补号会破坏该语义（数字键会选到本不该选的候选）。
    if (!items_[i].display_assigned && items_[i].display_index == 0 && i < 9) {
      items_[i].display_index = static_cast<uint32_t>(i + 1);
    }
    if (items_[i].page_index != i) {
      items_[i].page_index = static_cast<uint32_t>(i);
    }
    if (items_[i].global_index == 0 &&
        items_[i].display_index > 0 &&
        page_index_ * page_size_ + i == 0) {
      // 首页第一候选的 global_index 就是 0，保持不变即可
    }
  }

  // page_size 为 0 但有候选时，用当前页实际条数兜底，
  // 否则 page_count() 恒为 0，has_next_page() 永远 false。
  if (page_size_ == 0) page_size_ = static_cast<uint32_t>(items_.size());
  // total 小于已知下界时修正（引擎偶发只给当前页条数）。
  const uint32_t known_min = page_index_ * page_size_ +
                             static_cast<uint32_t>(items_.size());
  if (total_count_ < known_min) total_count_ = known_min;
}

bool CandidateListViewModel::SetHighlighted(uint32_t page_index) {
  if (items_.empty()) return false;
  const uint32_t clamped =
      page_index < items_.size() ? page_index
                                 : static_cast<uint32_t>(items_.size() - 1);
  if (clamped == highlighted_) return false;
  highlighted_ = clamped;
  return true;
}

bool CandidateListViewModel::MoveHighlight(int delta) {
  if (items_.empty() || delta == 0) return false;
  const long long target =
      static_cast<long long>(highlighted_) + delta;
  if (target < 0 || target >= static_cast<long long>(items_.size())) {
    return false;
  }
  highlighted_ = static_cast<uint32_t>(target);
  return true;
}

bool CandidateListViewModel::CycleHighlight(int delta) {
  if (items_.empty() || delta == 0) return false;
  const long long n = static_cast<long long>(items_.size());
  long long target = (static_cast<long long>(highlighted_) + delta) % n;
  if (target < 0) target += n;  // C++ 的 % 对负数会返回负值
  highlighted_ = static_cast<uint32_t>(target);
  return true;
}

bool CandidateListViewModel::WrapHighlightTo(uint32_t page_index) {
  if (items_.empty()) return false;
  const uint32_t n = static_cast<uint32_t>(items_.size());
  highlighted_ = page_index % n;
  return true;
}

std::wstring CandidateListViewModel::PageIndicator() const {
  if (page_size_ == 0 || total_count_ == 0) return std::wstring{};
  const uint32_t cur = page_index_ + 1;
  const uint32_t total = page_count();
  wchar_t buf[32] = {0};
  ::swprintf(buf, 32, L"%u/%u", cur, total);
  return std::wstring(buf);
}

std::wstring CandidateListViewModel::HighlightedDisplayLabel() const {
  const CandidateViewItem* it = Highlighted();
  if (it == nullptr || it->display_index == 0) return std::wstring{};
  wchar_t buf[16] = {0};
  ::swprintf(buf, 16, L"%u", it->display_index);
  return std::wstring(buf);
}

std::string CandidateListViewModel::DebugSummary() const {
  // 隐私：只输出**计数与状态**，不含候选文本与组合串内容。
  char buf[256];
  std::snprintf(buf, sizeof(buf),
                "state=%d comp_len=%zu items=%zu page=%u/%u total=%u hi=%u "
                "pending=%d",
                static_cast<int>(state_), composition_.size(), items_.size(),
                page_index_ + 1, page_count(), total_count_, highlighted_,
                has_pending_commit() ? 1 : 0);
  return std::string(buf);
}

}  // namespace focus