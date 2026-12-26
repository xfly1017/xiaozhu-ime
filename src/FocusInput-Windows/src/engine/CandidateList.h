// engine/CandidateList.h — 候选词数据结构（与 librime 类型完全隔离）
//
// 设计约束（见 docs/ARCHITECTURE.md §2 的三条硬边界）：
//   UI 层只依赖本结构，不得 include 任何 librime 头文件。
//   这样 UI 可独立测试，将来换引擎或重写 UI 都不互相牵连。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_ENGINE_CANDIDATE_LIST_H_
#define FOCUS_ENGINE_CANDIDATE_LIST_H_

#include <cstdint>
#include <string>
#include <vector>

namespace focus {

// 单条候选。
struct Candidate {
  std::wstring text;          // 候选文本（可能为词组或整句）
  std::wstring comment;       // 注释，可为空
  size_t index = 0;           // 展示序号，从 1 开始；0 表示不展示
};

// 一次候选查询的结果快照。
class CandidateList {
 public:
  void Clear() {
    items_.clear();
    page_ = 0;
    page_size_ = 0;
    total_ = 0;
  }

  bool empty() const { return items_.empty(); }
  size_t size() const { return items_.size(); }

  // 返回当前页的候选。page 从 0 开始。
  const std::vector<Candidate>& items() const { return items_; }

  void SetPage(std::vector<Candidate> items, size_t page, size_t page_size,
               size_t total) {
    items_ = std::move(items);
    page_ = page;
    page_size_ = page_size;
    total_ = total;
  }

  size_t page() const { return page_; }
  size_t page_size() const { return page_size_; }
  size_t total() const { return total_; }
  bool has_next_page() const { return page_ + 1 < page_count(); }
  bool has_prev_page() const { return page_ > 0; }
  size_t page_count() const {
    return page_size_ == 0 ? 0 : (total_ + page_size_ - 1) / page_size_;
  }

  // 按展示序号（1-based）取候选；越界返回 nullptr。
  const Candidate* ByDisplayIndex(size_t display_index) const {
    if (display_index == 0) return nullptr;
    for (const auto& c : items_) {
      if (c.index == display_index) return &c;
    }
    return nullptr;
  }

  // 按页内位置取（0-based）。
  const Candidate* At(size_t offset) const {
    return offset < items_.size() ? &items_[offset] : nullptr;
  }

 private:
  std::vector<Candidate> items_;
  size_t page_ = 0;
  size_t page_size_ = 0;
  size_t total_ = 0;
};

}  // namespace focus

#endif  // FOCUS_ENGINE_CANDIDATE_LIST_H_