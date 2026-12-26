#ifndef FOCUS_COMPOSITION_EDITOR_H_
#define FOCUS_COMPOSITION_EDITOR_H_

#include <algorithm>
#include <string>

namespace focus_core {

// Raw spelling positions are ASCII byte offsets, independent of display spacing.
class CompositionEditor {
 public:
  const std::string& text() const { return text_; }
  size_t cursor() const { return cursor_; }
  void Reset(std::string text = {}) {
    text_ = std::move(text);
    cursor_ = text_.size();
  }
  void Seek(size_t position) { cursor_ = std::min(position, text_.size()); }
  void Left() { if (cursor_) --cursor_; }
  void Right() { if (cursor_ < text_.size()) ++cursor_; }
  bool Insert(char letter) {
    if (text_.size() >= 64 || !((letter >= 'a' && letter <= 'z') || letter == '\'')) return false;
    text_.insert(cursor_++, 1, letter);
    return true;
  }
  bool Backspace() {
    if (!cursor_) return false;
    text_.erase(--cursor_, 1);
    return true;
  }
  bool Delete() {
    if (cursor_ == text_.size()) return false;
    text_.erase(cursor_, 1);
    return true;
  }

 private:
  std::string text_;
  size_t cursor_ = 0;
};
}  // namespace focus_core
#endif
