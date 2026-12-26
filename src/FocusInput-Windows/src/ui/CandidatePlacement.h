#ifndef FOCUS_UI_CANDIDATE_PLACEMENT_H_
#define FOCUS_UI_CANDIDATE_PLACEMENT_H_

#include <windows.h>
#include <algorithm>

namespace focus {
enum class WindowPlacement : int { kAboveCaret, kBelowCaret, kAuto };

// All rectangles are physical screen pixels, including negative monitor origins.
inline POINT CandidateOrigin(const RECT& anchor, SIZE size, const RECT& work,
                              int gap, WindowPlacement placement) {
  const LONG below = anchor.bottom + gap;
  const LONG above = anchor.top - size.cy - gap;
  bool use_above = placement == WindowPlacement::kAboveCaret;
  if (placement == WindowPlacement::kAuto) {
    use_above = below + size.cy > work.bottom &&
        (above >= work.top || anchor.top - work.top > work.bottom - anchor.bottom);
  }
  const LONG maximum_x = (std::max)(work.left, work.right - size.cx);
  const LONG maximum_y = (std::max)(work.top, work.bottom - size.cy);
  return {std::clamp(anchor.left, work.left, maximum_x),
          std::clamp(use_above ? above : below, work.top, maximum_y)};
}
}  // namespace focus
#endif
