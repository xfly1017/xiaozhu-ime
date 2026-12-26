// tsf/CaretAnchor.h — 光标锚点探测的分类与放置决策（纯逻辑，可单测）
//
// 为什么单独成文件：这段判断过去混在 PositionCandidateWindow 的 lambda 里，
// 只能靠"在真实宿主里试"来验证。抽成纯函数后，五种失败形态（无布局、
// 空矩形、被裁剪、context 断开、无视图）都能用单元测试固定。
//
// 关键依据（Microsoft Learn，ITfContextView::GetTextExt）：
//   · 返回 **TS_E_NOLAYOUT** 表示"文本尚未渲染 / 上下文还没算出布局"。
//     这是**正常状态**（首帧、滚动中、DPI 切换），不是错误。
//     SDK 中 TS_E_NOLAYOUT（TextStor.h:116）与 TF_E_NOLAYOUT（msctf.h:744）
//     是同一个值 MAKE_HRESULT(SEVERITY_ERROR, FACILITY_ITF, 0x0206)。
//   · 返回 S_OK 但 prc = {0,0,0,0}：文档最小化或该文本当前不可见。
//   · pfClipped = TRUE：包围盒只覆盖可见部分，不含完整范围。
//     矩形**仍然标识文本在屏幕上的位置**，可以用作锚点，但不可当作范围全貌。
//
// 本文件不 include msctf.h 之外的任何东西，也不产生链接依赖。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_TSF_CARET_ANCHOR_H_
#define FOCUS_TSF_CARET_ANCHOR_H_

#ifdef WIN32_LEAN_AND_MEAN
#undef WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <msctf.h>

namespace focus {

// GetTextExt 的一次探测结果。
enum class CaretProbeStatus : int {
  kOk = 0,         // 拿到可信矩形
  kClipped,        // 拿到矩形，但只覆盖可见部分（仍可作锚点）
  kEmptyRect,      // S_OK + 空矩形：最小化 / 文本不可见
  kNoLayout,       // TS_E_NOLAYOUT / TF_E_NOLAYOUT：布局暂不可用
  kDisconnected,   // context 已不在文档栈上
  kNoView,         // 没有活动视图
  kNoSelection,    // 取不到选区且没有组合
  kFailed,         // 其它失败（含 TF_E_NOLOCK：cookie 用错）
};

enum class CaretProbeSource : int {
  kNone = 0,
  kTextExt,
  kHwndCaret,
  kCursorFallback,
};

// 放置决策。
enum class CaretDecision : int {
  kPlace = 0,     // 用当前矩形定位
  kKeepCurrent,   // 保持原位，不动窗口（避免可见窗口突然跳走）
  kTryFallback,   // 继续走下一级回退
  kHide,          // 收起窗口（锚点已失效，留着就是残窗）
};

// 矩形是否可用作锚点。
//
// 判据只有两条：**高度为正**、且**左右不倒置**。不要求宽度为正，因为
// GetTextExt 对插入符和空选区经常返回**零宽**矩形（right == left）——
// 宽度为 0 是合法的插入符形态，x 坐标仍然可信，正好是候选窗需要的锚点。
//
// 真正无效的只有 height == 0 的那一类，其中 {0,0,0,0} 是微软文档明确的
// "文档最小化或文本不可见"信号，必须被拒绝。
//
// R-1（阶段一收尾修正）：初版写成 rect.right > rect.left，把零宽插入符
// 误判成 kEmptyRect，会让只报零宽矩形的宿主流失文本锚点、被迫降级到鼠标。
// 已改为 >=：{0,0,0,0} 仍被拒（高度 0），倒置矩形仍被拒。
inline bool IsUsableCaretRect(const RECT& rect) {
  return rect.right >= rect.left && rect.bottom > rect.top;
}

// 把 GetTextExt 的返回值翻译成明确状态。
// 顺序很重要：先判 HRESULT，再判矩形，最后才看 clipped。
inline CaretProbeStatus ClassifyTextExt(HRESULT hr, BOOL clipped,
                                        const RECT& rect) {
  if (hr == TF_E_NOLAYOUT) return CaretProbeStatus::kNoLayout;
  if (hr == TF_E_DISCONNECTED) return CaretProbeStatus::kDisconnected;
  if (FAILED(hr)) return CaretProbeStatus::kFailed;
  if (!IsUsableCaretRect(rect)) return CaretProbeStatus::kEmptyRect;
  if (clipped != FALSE) return CaretProbeStatus::kClipped;
  return CaretProbeStatus::kOk;
}

// 一次探测是否算"拿到了锚点"。
inline bool CaretProbeResolved(CaretProbeStatus status) {
  return status == CaretProbeStatus::kOk ||
         status == CaretProbeStatus::kClipped;
}

// 主探测（GetTextExt）之后怎么走。
//
// 规则与理由：
//   · kDisconnected → 一律收起。context 都不在文档栈上了，候选窗留着就是
//     "过时的残窗"，比不显示更糟。
//   · 拿到矩形 → 直接放置。clipped 也放：矩形仍标定文本在屏幕上的位置，
//     贴住可见部分比贴住鼠标可信。
//   · 没拿到矩形时，**只有窗口本来就没显示**才允许回退到 hwndCaret / 鼠标。
//     窗口已经显示时保持原位 —— 这正是"候选窗突然飞到鼠标旁边"的修复点。
inline CaretDecision DecideAfterPrimaryProbe(CaretProbeStatus status,
                                             bool window_visible) {
  if (status == CaretProbeStatus::kDisconnected) return CaretDecision::kHide;
  if (CaretProbeResolved(status)) return CaretDecision::kPlace;
  return window_visible ? CaretDecision::kKeepCurrent
                        : CaretDecision::kTryFallback;
}

// 回退链（hwndCaret → 鼠标）之后的决策。
// 同样遵守"可见就不跳"：拿不到锚点时不把已显示的窗口丢到鼠标位置。
inline CaretDecision DecideAfterFallback(bool resolved, bool window_visible) {
  if (resolved) return CaretDecision::kPlace;
  return window_visible ? CaretDecision::kKeepCurrent : CaretDecision::kPlace;
}

// 诊断用短名（写入 ProbeLog，便于统计"哪些应用完全取不到光标矩形"）。
inline const char* CaretProbeStatusName(CaretProbeStatus status) {
  switch (status) {
    case CaretProbeStatus::kOk: return "ok";
    case CaretProbeStatus::kClipped: return "clipped";
    case CaretProbeStatus::kEmptyRect: return "empty-rect";
    case CaretProbeStatus::kNoLayout: return "no-layout";
    case CaretProbeStatus::kDisconnected: return "disconnected";
    case CaretProbeStatus::kNoView: return "no-view";
    case CaretProbeStatus::kNoSelection: return "no-selection";
    case CaretProbeStatus::kFailed: return "failed";
  }
  return "unknown";
}

}  // namespace focus

#endif  // FOCUS_TSF_CARET_ANCHOR_H_
