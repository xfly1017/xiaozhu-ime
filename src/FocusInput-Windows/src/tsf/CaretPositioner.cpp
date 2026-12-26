// tsf/CaretPositioner.cpp
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include "tsf/CaretPositioner.h"

#include <memory>

#include "tsf/FocusEditSession.h"

namespace focus {
namespace {

// 探测原始结果。故意与 CaretDiagnostics 分开：
// 前者只描述"探测看到了什么"，后者还要加上"策略怎么看、最后怎么走"。
struct CaretProbeOutcome {
  CaretProbeStatus status = CaretProbeStatus::kNoView;
  RECT box{};
  HRESULT view_hr = S_OK;
  HRESULT selection_hr = S_OK;
  HRESULT ext_hr = S_OK;
  bool saw_selection = false;
  bool saw_composition_range = false;
};

// 只读探测任务。与阶段一版本逐条对应，仅多记录了 HRESULT。
class CaretProbeTask final : public EditSessionTask {
 public:
  CaretProbeTask(ITfContext* context, ITfComposition* composition,
                 std::shared_ptr<CaretProbeOutcome> outcome)
      : context_(context),
        composition_(composition),
        outcome_(std::move(outcome)) {}

  HRESULT Execute(TfEditCookie ec) override {
    ITfContext* context = context_.get();
    if (context == nullptr || outcome_ == nullptr) return E_UNEXPECTED;

    ITfContextView* view = nullptr;
    outcome_->view_hr = context->GetActiveView(&view);
    if (FAILED(outcome_->view_hr) || view == nullptr) {
      outcome_->status = CaretProbeStatus::kNoView;
      return S_OK;
    }

    // 先问"选区"（真正的光标），再问"组合范围"（选区取不到时）。
    // 两级都用 ClassifyTextExt 统一分类，避免"无布局"和"空矩形"混成一种失败。
    CaretProbeStatus pending = CaretProbeStatus::kNoSelection;
    ITfRange* range = nullptr;
    TF_SELECTION selection = {};
    ULONG fetched = 0;
    outcome_->selection_hr = context->GetSelection(
        ec, TF_DEFAULT_SELECTION, 1, &selection, &fetched);
    if (SUCCEEDED(outcome_->selection_hr) && fetched > 0 &&
        selection.range != nullptr) {
      outcome_->saw_selection = true;
      range = selection.range;
      RECT rect = {};
      BOOL clipped = FALSE;
      outcome_->ext_hr = view->GetTextExt(ec, range, &rect, &clipped);
      pending = ClassifyTextExt(outcome_->ext_hr, clipped, rect);
      if (CaretProbeResolved(pending)) {
        outcome_->box = rect;
        outcome_->status = pending;
      }
      range->Release();
    }

    ITfComposition* composition = composition_.get();
    if (!CaretProbeResolved(outcome_->status) &&
        pending != CaretProbeStatus::kDisconnected && composition != nullptr &&
        SUCCEEDED(composition->GetRange(&range)) && range != nullptr) {
      outcome_->saw_composition_range = true;
      RECT rect = {};
      BOOL clipped = FALSE;
      const HRESULT hr = view->GetTextExt(ec, range, &rect, &clipped);
      outcome_->ext_hr = hr;
      const CaretProbeStatus second = ClassifyTextExt(hr, clipped, rect);
      if (CaretProbeResolved(second)) {
        outcome_->box = rect;
        outcome_->status = second;
      } else if (second == CaretProbeStatus::kDisconnected ||
                 pending == CaretProbeStatus::kNoSelection) {
        // 选区压根没取到，组合范围的失败原因更有信息量。
        pending = second;
      }
      range->Release();
    }

    if (!CaretProbeResolved(outcome_->status)) {
      outcome_->status = pending;
    }
    view->Release();
    return S_OK;
  }

 private:
  ComRef<ITfContext> context_;
  ComRef<ITfComposition> composition_;
  std::shared_ptr<CaretProbeOutcome> outcome_;
};

// 生产回退探针。
class SystemFallbackProbe final : public CaretFallbackProbe {
 public:
  bool HwndCaret(RECT* out) override {
    if (out == nullptr) return false;
    GUITHREADINFO info = {};
    info.cbSize = sizeof(info);
    const HWND foreground = ::GetForegroundWindow();
    const DWORD host_thread =
        foreground != nullptr ? ::GetWindowThreadProcessId(foreground, nullptr)
                              : 0;
    if (host_thread == 0 || !::GetGUIThreadInfo(host_thread, &info) ||
        info.hwndCaret == nullptr) {
      return false;
    }
    POINT top{info.rcCaret.left, info.rcCaret.top};
    POINT bottom{info.rcCaret.right, info.rcCaret.bottom};
    ::ClientToScreen(info.hwndCaret, &top);
    ::ClientToScreen(info.hwndCaret, &bottom);
    out->left = top.x;
    out->top = top.y;
    out->right = bottom.x;
    out->bottom = bottom.y;
    return true;
  }

  bool CursorCell(RECT* out) override {
    if (out == nullptr) return false;
    POINT cursor{};
    if (!::GetCursorPos(&cursor)) return false;
    // 与历史实现保持一致：候选窗落在鼠标右下方 20 像素处。
    out->left = cursor.x;
    out->top = cursor.y - 20;
    out->right = cursor.x + 1;
    out->bottom = cursor.y;
    return true;
  }
};

CaretFailureReason ReasonFromStatus(CaretProbeStatus status) {
  switch (status) {
    case CaretProbeStatus::kOk:
    case CaretProbeStatus::kClipped:
      return CaretFailureReason::kNone;
    case CaretProbeStatus::kEmptyRect:
      return CaretFailureReason::kEmptyRect;
    case CaretProbeStatus::kNoLayout:
      return CaretFailureReason::kNoLayout;
    case CaretProbeStatus::kDisconnected:
      return CaretFailureReason::kDisconnected;
    case CaretProbeStatus::kNoView:
      return CaretFailureReason::kNoView;
    case CaretProbeStatus::kNoSelection:
      return CaretFailureReason::kNoSelection;
    case CaretProbeStatus::kFailed:
      return CaretFailureReason::kTextExtFailed;
  }
  return CaretFailureReason::kTextExtFailed;
}

}  // namespace

const char* CaretFailureReasonName(CaretFailureReason reason) {
  switch (reason) {
    case CaretFailureReason::kNone: return "ok";
    case CaretFailureReason::kNoContext: return "no-context";
    case CaretFailureReason::kSessionRejected: return "session-rejected";
    case CaretFailureReason::kNoView: return "no-view";
    case CaretFailureReason::kNoSelection: return "no-selection";
    case CaretFailureReason::kNoLayout: return "notext-nolayout";
    case CaretFailureReason::kTextExtFailed: return "notext";
    case CaretFailureReason::kEmptyRect: return "empty-rect";
    case CaretFailureReason::kClippedRejected: return "clipped-rejected";
    case CaretFailureReason::kDisconnected: return "disconnected";
  }
  return "unknown";
}

const char* CaretDiagnosticTag(CaretFailureReason reason) {
  switch (reason) {
    case CaretFailureReason::kNone: return "caret-ok";
    case CaretFailureReason::kNoContext: return "caret-no-context";
    case CaretFailureReason::kSessionRejected: return "caret-session-rejected";
    case CaretFailureReason::kNoView: return "caret-no-view";
    case CaretFailureReason::kNoSelection: return "caret-no-selection";
    case CaretFailureReason::kNoLayout: return "caret-notext-nolayout";
    case CaretFailureReason::kTextExtFailed: return "caret-notext";
    case CaretFailureReason::kEmptyRect: return "caret-empty-rect";
    case CaretFailureReason::kClippedRejected: return "caret-clipped-rejected";
    case CaretFailureReason::kDisconnected: return "caret-disconnected";
  }
  return "caret-unknown";
}

CaretFallbackProbe& SystemCaretFallback() {
  static SystemFallbackProbe fallback;
  return fallback;
}

CaretDiagnostics ResolveCaretAnchor(ITfContext* context,
                                    ITfComposition* composition,
                                    TfClientId client_id,
                                    bool window_visible,
                                    const CaretPolicy& policy,
                                    CaretFallbackProbe* fallback) {
  CaretDiagnostics d;
  d.window_visible = window_visible;
  CaretFallbackProbe& probe =
      fallback != nullptr ? *fallback : SystemCaretFallback();

  if (context == nullptr) {
    // 与阶段一一致：没有 context 视同"没有视图"，不直接收起
    // （窗口若已显示，由决策层保持原位）。
    d.status = CaretProbeStatus::kNoView;
    d.reason = CaretFailureReason::kNoContext;
  } else {
    auto outcome = std::make_shared<CaretProbeOutcome>();
    auto result = std::make_shared<EditSessionResult>();
    const bool accepted = RunEditSession(
        client_id, context,
        std::make_unique<CaretProbeTask>(context, composition, outcome), result,
        EditSessionMode::kSync, EditSessionAccess::kRead);

    d.request_hr = result->request;
    d.session_hr = result->session;
    d.apply_hr = result->apply;
    d.view_hr = outcome->view_hr;
    d.selection_hr = outcome->selection_hr;
    d.ext_hr = outcome->ext_hr;

    if (!accepted) {
      // 会话没被受理：探测代码一行都没跑。这时候报告 notext 是误导——
      // 真正的成因是"锁没拿到"，必须单独成一个原因码。
      d.status = CaretProbeStatus::kFailed;
      d.reason = CaretFailureReason::kSessionRejected;
    } else {
      d.status = outcome->status;
      d.reason = ReasonFromStatus(outcome->status);
      if (d.status == CaretProbeStatus::kClipped && !policy.accept_clipped) {
        d.reason = CaretFailureReason::kClippedRejected;
      }
    }
    if (d.reason == CaretFailureReason::kNone) {
      d.rect = outcome->box;
      d.rect_usable = IsUsableCaretRect(outcome->box);
    }
  }

  // 决策：先按"策略眼里这一状态是否可用"折算一次，再交给统一决策函数。
  // 折算只会把"拿到但被拒绝"的 clipped 降级成 kEmptyRect，语义等价。
  const CaretProbeStatus effective =
      (d.status == CaretProbeStatus::kClipped && !policy.accept_clipped)
          ? CaretProbeStatus::kEmptyRect
          : d.status;
  d.decision = DecideAfterPrimaryProbe(effective, window_visible);

  if (d.decision == CaretDecision::kPlace) {
    d.source = CaretProbeSource::kTextExt;
    return d;
  }
  if (d.decision != CaretDecision::kTryFallback) {
    // kKeepCurrent：已显示的窗口保持原位；kHide：交给调用方收起。
    if (d.decision == CaretDecision::kKeepCurrent) d.rect_usable = false;
    return d;
  }

  // 第二级：前台宿主线程的插入符（传统 Win32 编辑控件）。
  bool resolved = false;
  RECT hwnd_rect = {};
  if (probe.HwndCaret(&hwnd_rect) && IsUsableCaretRect(hwnd_rect)) {
    d.rect = hwnd_rect;
    d.source = CaretProbeSource::kHwndCaret;
    d.rect_usable = true;
    resolved = true;
  }

  if (DecideAfterFallback(resolved, window_visible) ==
      CaretDecision::kKeepCurrent) {
    // 拿不到锚点但窗口已显示：不动它，这是"候选窗突然飞到鼠标旁边"的修复点。
    d.decision = CaretDecision::kKeepCurrent;
    d.source = CaretProbeSource::kNone;
    d.rect_usable = false;
    return d;
  }

  d.decision = CaretDecision::kPlace;
  if (!resolved) {
    RECT cursor_rect = {};
    if (probe.CursorCell(&cursor_rect)) {
      d.rect = cursor_rect;
      d.source = CaretProbeSource::kCursorFallback;
      d.rect_usable = true;
    } else {
      d.source = CaretProbeSource::kNone;
      d.rect_usable = false;
    }
  }
  return d;
}

}  // namespace focus
