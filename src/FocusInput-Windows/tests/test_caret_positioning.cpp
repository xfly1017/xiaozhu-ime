// tests/test_caret_positioning.cpp — L1 假宿主：候选窗定位决策与矩形
//
// 这组测试要回答的问题只有一个：
//   **阶段一新增的定位规则，在代码连接层面是不是真的按设计执行了？**
//
// 做法：造一个假的 ITfContext / ITfContextView / ITfRange，让
// ResolveCaretAnchor 走**完全相同的生产代码路径**（同步编辑会话 → GetTextExt →
// 分类 → 决策 → 回退链），只把"编辑器怎么回答"换成本测试指定的形态。
//
// 边界（必须明确）：这里证明的是"决策与接线正确"，
// **不能替代真实 Windows 宿主验证** —— 真实宿主里 GetTextExt 到底返回什么，
// 只有装到 Chrome / VS Code / 记事本里跑才知道（见 L1-REPORT.md 第五节）。
//
// 不做的三件事：不注入键鼠、不切前台窗口、不真的显示候选窗
// （FOCUS_TEST_NO_SHOW 打开时 Show() 连 ShowWindow 都不会调用）。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include "tests/test_framework.h"
#include "tsf/CaretPositioner.h"
#include "ui/CandidateWindow.h"

#include <atomic>
#include <string>

using namespace focus;

namespace {

constexpr TfEditCookie kFakeCookie = 0x5A5A;

// ---------------------------------------------------------------------------
// 假宿主：视图返回形态
// ---------------------------------------------------------------------------
enum class TextExtMode {
  kRect = 0,       // S_OK + 正常矩形
  kClippedRect,    // S_OK + 矩形，pfClipped = TRUE
  kZeroWidthRect,  // S_OK + 零宽矩形（插入符 / 空选区，R-1）
  kAllZeroRect,    // S_OK + {0,0,0,0}（最小化 / 文本不可见）
  kNoLayout,       // TS_E_NOLAYOUT
  kDisconnected,   // TF_E_DISCONNECTED
  kOtherFailure,   // TF_E_NOLOCK 之类
};

const RECT kCaretRect{100, 200, 102, 220};
const RECT kHwndRect{300, 400, 302, 420};
const RECT kCursorRect{900, 800, 901, 780};

// ---------------------------------------------------------------------------
// COM 基类：够用就行的引用计数
// ---------------------------------------------------------------------------
class FakeCom {
 public:
  virtual ~FakeCom() = default;
  ULONG AddRef() { return ++refs_; }
  ULONG Release() {
    const ULONG left = --refs_;
    if (left == 0) delete this;
    return left;
  }

 protected:
  std::atomic<ULONG> refs_{1};
};

// ---------------------------------------------------------------------------
// 假 ITfRange：生产代码只调用 Release()，其余一律 E_NOTIMPL。
// ---------------------------------------------------------------------------
class FakeRange final : public ITfRange, public FakeCom {
 public:
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (ppv == nullptr) return E_INVALIDARG;
    if (riid == IID_ITfRange || riid == IID_IUnknown) {
      *ppv = static_cast<ITfRange*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return FakeCom::AddRef(); }
  ULONG STDMETHODCALLTYPE Release() override { return FakeCom::Release(); }

  HRESULT STDMETHODCALLTYPE GetText(TfEditCookie, DWORD, WCHAR*, ULONG,
                                    ULONG*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE SetText(TfEditCookie, DWORD, const WCHAR*,
                                    LONG) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE GetFormattedText(TfEditCookie,
                                             IDataObject**) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE GetEmbedded(TfEditCookie, REFGUID, REFIID,
                                        IUnknown**) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE InsertEmbedded(TfEditCookie, DWORD,
                                           IDataObject*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE ShiftStart(TfEditCookie, LONG, LONG*,
                                       const TF_HALTCOND*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE ShiftEnd(TfEditCookie, LONG, LONG*,
                                     const TF_HALTCOND*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE ShiftStartToRange(TfEditCookie, ITfRange*,
                                              TfAnchor) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE ShiftEndToRange(TfEditCookie, ITfRange*,
                                            TfAnchor) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE ShiftStartRegion(TfEditCookie, TfShiftDir,
                                             BOOL*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE ShiftEndRegion(TfEditCookie, TfShiftDir,
                                           BOOL*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE IsEmpty(TfEditCookie, BOOL*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE Collapse(TfEditCookie, TfAnchor) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE IsEqualStart(TfEditCookie, ITfRange*, TfAnchor,
                                         BOOL*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE IsEqualEnd(TfEditCookie, ITfRange*, TfAnchor,
                                       BOOL*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE CompareStart(TfEditCookie, ITfRange*, TfAnchor,
                                         LONG*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE CompareEnd(TfEditCookie, ITfRange*, TfAnchor,
                                       LONG*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE AdjustForInsert(TfEditCookie, ULONG,
                                            BOOL*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE GetGravity(TfGravity*, TfGravity*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE SetGravity(TfEditCookie, TfGravity,
                                       TfGravity) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE Clone(ITfRange**) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE GetContext(ITfContext**) override {
    return E_NOTIMPL;
  }
};

// ---------------------------------------------------------------------------
// 假 ITfContextView：唯一的可编程点是 GetTextExt
// ---------------------------------------------------------------------------
class FakeView final : public ITfContextView, public FakeCom {
 public:
  FakeView(TextExtMode mode, RECT rect) : mode_(mode), rect_(rect) {}

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (ppv == nullptr) return E_INVALIDARG;
    if (riid == IID_ITfContextView || riid == IID_IUnknown) {
      *ppv = static_cast<ITfContextView*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return FakeCom::AddRef(); }
  ULONG STDMETHODCALLTYPE Release() override { return FakeCom::Release(); }

  HRESULT STDMETHODCALLTYPE GetRangeFromPoint(TfEditCookie, const POINT*, DWORD,
                                              ITfRange**) override {
    return E_NOTIMPL;
  }

  HRESULT STDMETHODCALLTYPE GetTextExt(TfEditCookie ec, ITfRange* range,
                                       RECT* prc, BOOL* pfClipped) override {
    if (prc == nullptr || pfClipped == nullptr) return E_INVALIDARG;
    if (range == nullptr) return E_INVALIDARG;
    ++calls_;
    last_cookie_ = ec;
    switch (mode_) {
      case TextExtMode::kRect:
        *prc = rect_;
        *pfClipped = FALSE;
        return S_OK;
      case TextExtMode::kClippedRect:
        *prc = rect_;
        *pfClipped = TRUE;
        return S_OK;
      case TextExtMode::kZeroWidthRect:
        // 零宽但高度为正：合法的插入符矩形（阶段一 R-1 修正点）。
        *prc = rect_;
        *pfClipped = FALSE;
        return S_OK;
      case TextExtMode::kAllZeroRect:
        // 微软文档：最小化 / 文本不可见时返回 S_OK + {0,0,0,0}。
        *prc = RECT{0, 0, 0, 0};
        *pfClipped = FALSE;
        return S_OK;
      case TextExtMode::kNoLayout:
        *prc = RECT{0, 0, 0, 0};
        *pfClipped = FALSE;
        return TS_E_NOLAYOUT;
      case TextExtMode::kDisconnected:
        return TF_E_DISCONNECTED;
      case TextExtMode::kOtherFailure:
        return TF_E_NOLOCK;
    }
    return E_FAIL;
  }

  HRESULT STDMETHODCALLTYPE GetScreenExt(RECT*) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE GetWnd(HWND*) override { return E_NOTIMPL; }

  int calls() const { return calls_; }
  TfEditCookie last_cookie() const { return last_cookie_; }

 private:
  TextExtMode mode_;
  RECT rect_;
  int calls_ = 0;
  TfEditCookie last_cookie_ = 0;
};

// ---------------------------------------------------------------------------
// 假 ITfContext：编辑会话的受理语义与真实 TSF 对齐
//   · 受理同步请求：DoEditSession 当场执行，*phrSession = 会话体返回值
//   · 拒绝同步请求：返回 S_OK，*phrSession = TF_E_SYNCHRONOUS
//   · 请求本身失败：返回 E_FAIL
// ---------------------------------------------------------------------------
class FakeContext final : public ITfContext, public FakeCom {
 public:
  FakeContext() = default;

  // ---- 可编程点 ----
  bool has_view = true;
  bool has_selection = true;
  bool reject_session = false;   // 同步被拒（TF_E_SYNCHRONOUS）
  bool fail_request = false;     // RequestEditSession 直接失败
  TextExtMode mode = TextExtMode::kRect;
  RECT rect = kCaretRect;

  // ---- 观测点 ----
  DWORD last_flags = 0;
  int request_count = 0;
  int do_edit_session_count = 0;
  int view_calls = 0;

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (ppv == nullptr) return E_INVALIDARG;
    if (riid == IID_ITfContext || riid == IID_IUnknown) {
      *ppv = static_cast<ITfContext*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return FakeCom::AddRef(); }
  ULONG STDMETHODCALLTYPE Release() override { return FakeCom::Release(); }

  HRESULT STDMETHODCALLTYPE RequestEditSession(TfClientId, ITfEditSession* pes,
                                               DWORD flags,
                                               HRESULT* phr_session) override {
    ++request_count;
    last_flags = flags;
    if (fail_request) {
      if (phr_session != nullptr) *phr_session = E_FAIL;
      return E_FAIL;
    }
    if (phr_session == nullptr) return E_INVALIDARG;
    if (reject_session) {
      // 真实 TSF 的同步拒绝形态：调用成功返回，会话结果为错误码。
      *phr_session = TF_E_SYNCHRONOUS;
      return S_OK;
    }
    if (pes == nullptr) return E_INVALIDARG;
    ++do_edit_session_count;
    *phr_session = pes->DoEditSession(kFakeCookie);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE InWriteSession(TfClientId, BOOL*) override {
    return E_NOTIMPL;
  }

  HRESULT STDMETHODCALLTYPE GetSelection(TfEditCookie, ULONG, ULONG ul_count,
                                         TF_SELECTION* selection,
                                         ULONG* fetched) override {
    if (selection == nullptr || fetched == nullptr || ul_count == 0) {
      return E_INVALIDARG;
    }
    selection[0].range = nullptr;
    if (!has_selection) {
      *fetched = 0;
      return S_OK;
    }
    // 交给调用方 Release 一次（生产代码正是这么做的）。
    selection[0].range = new FakeRange();
    *fetched = 1;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE SetSelection(TfEditCookie, ULONG,
                                         const TF_SELECTION*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE GetStart(TfEditCookie, ITfRange**) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE GetEnd(TfEditCookie, ITfRange**) override {
    return E_NOTIMPL;
  }

  HRESULT STDMETHODCALLTYPE GetActiveView(ITfContextView** view) override {
    if (view == nullptr) return E_INVALIDARG;
    ++view_calls;
    *view = nullptr;
    if (!has_view) return E_FAIL;
    *view = new FakeView(mode, rect);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE EnumViews(IEnumTfContextViews**) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE GetStatus(TF_STATUS*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE GetProperty(REFGUID, ITfProperty**) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE GetAppProperty(REFGUID,
                                           ITfReadOnlyProperty**) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE TrackProperties(const GUID**, ULONG, const GUID**,
                                            ULONG,
                                            ITfReadOnlyProperty**) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE EnumProperties(IEnumTfProperties**) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE GetDocumentMgr(ITfDocumentMgr**) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE CreateRangeBackup(TfEditCookie, ITfRange*,
                                              ITfRangeBackup**) override {
    return E_NOTIMPL;
  }
};

// ---------------------------------------------------------------------------
// 假回退探针：把"有没有 hwnd 插入符"和"鼠标在哪"变成确定值
// ---------------------------------------------------------------------------
class FakeFallback final : public CaretFallbackProbe {
 public:
  bool has_hwnd = false;
  bool has_cursor = true;
  int hwnd_calls = 0;
  int cursor_calls = 0;

  bool HwndCaret(RECT* out) override {
    ++hwnd_calls;
    if (!has_hwnd || out == nullptr) return false;
    *out = kHwndRect;
    return true;
  }
  bool CursorCell(RECT* out) override {
    ++cursor_calls;
    if (!has_cursor || out == nullptr) return false;
    *out = kCursorRect;
    return true;
  }
};

CaretDiagnostics Resolve(FakeContext* context, bool window_visible,
                         const CaretPolicy& policy, FakeFallback* fallback) {
  return ResolveCaretAnchor(
      context, nullptr, /*client_id=*/0x1234, window_visible, policy, fallback);
}

}  // namespace

// ===========================================================================
// 一、能拿到文本矩形
// ===========================================================================

TEST(CaretPositioning, TextExtRectPlacesAtCaret) {
  FakeContext context;
  FakeFallback fallback;
  const CaretDiagnostics d = Resolve(&context, false, CaretPolicy(), &fallback);
  EXPECT_TRUE(d.decision == CaretDecision::kPlace);
  EXPECT_TRUE(d.source == CaretProbeSource::kTextExt);
  EXPECT_TRUE(d.reason == CaretFailureReason::kNone);
  EXPECT_TRUE(d.status == CaretProbeStatus::kOk);
  EXPECT_EQ(d.rect.left, kCaretRect.left);
  EXPECT_EQ(d.rect.top, kCaretRect.top);
  // 拿到文本锚点就不该再走回退。
  EXPECT_EQ(fallback.hwnd_calls, 0);
  EXPECT_EQ(fallback.cursor_calls, 0);
}

TEST(CaretPositioning, ClippedRectIsAcceptedAsAnchor) {
  // 阶段一的核心行为之一：clipped 仍然标定文本在屏幕上的位置，
  // 用它比退回鼠标可信。旧实现对 clipped 是硬拒绝。
  FakeContext context;
  context.mode = TextExtMode::kClippedRect;
  FakeFallback fallback;
  const CaretDiagnostics d = Resolve(&context, false, CaretPolicy(), &fallback);
  EXPECT_TRUE(d.status == CaretProbeStatus::kClipped);
  EXPECT_TRUE(d.reason == CaretFailureReason::kNone);
  EXPECT_TRUE(d.decision == CaretDecision::kPlace);
  EXPECT_TRUE(d.source == CaretProbeSource::kTextExt);
  EXPECT_EQ(fallback.cursor_calls, 0);
}

TEST(CaretPositioning, ClippedRejectedByPolicyIsItsOwnReason) {
  // 策略层拒绝 clipped 时必须给出独立原因码，不能并到 "notext" 里 ——
  // 否则下一轮日志又会分不清"没拿到"和"拿到了但不要"。
  FakeContext context;
  context.mode = TextExtMode::kClippedRect;
  FakeFallback fallback;
  CaretPolicy strict;
  strict.accept_clipped = false;
  const CaretDiagnostics d = Resolve(&context, true, strict, &fallback);
  EXPECT_TRUE(d.status == CaretProbeStatus::kClipped);
  EXPECT_TRUE(d.reason == CaretFailureReason::kClippedRejected);
  // 窗口已显示 → 保持原位，不许跳到鼠标。
  EXPECT_TRUE(d.decision == CaretDecision::kKeepCurrent);
  EXPECT_EQ(fallback.cursor_calls, 0);
}

TEST(CaretPositioning, ZeroWidthRectIsUsable) {
  // R-1：GetTextExt 对插入符常返回零宽矩形。它必须被当作有效锚点，
  // 否则这些宿主会被白白降级到鼠标。
  FakeContext context;
  context.mode = TextExtMode::kZeroWidthRect;
  context.rect = RECT{640, 480, 640, 500};
  FakeFallback fallback;
  const CaretDiagnostics d = Resolve(&context, false, CaretPolicy(), &fallback);
  EXPECT_TRUE(d.reason == CaretFailureReason::kNone);
  EXPECT_TRUE(d.decision == CaretDecision::kPlace);
  EXPECT_EQ(d.rect.left, 640);
  EXPECT_EQ(d.rect.right, 640);
  EXPECT_EQ(fallback.cursor_calls, 0);
}

// ===========================================================================
// 二、矩形不可用
// ===========================================================================

TEST(CaretPositioning, AllZeroRectIsRejected) {
  // {0,0,0,0} 是"最小化 / 文本不可见"，不能当坐标用 —— 这条不能因为 R-1 放宽。
  FakeContext context;
  context.mode = TextExtMode::kAllZeroRect;
  FakeFallback fallback;
  const CaretDiagnostics d = Resolve(&context, false, CaretPolicy(), &fallback);
  EXPECT_TRUE(d.status == CaretProbeStatus::kEmptyRect);
  EXPECT_TRUE(d.reason == CaretFailureReason::kEmptyRect);
  // 窗口未显示 → 允许退到回退链，最终用鼠标位置。
  EXPECT_TRUE(d.decision == CaretDecision::kPlace);
  EXPECT_TRUE(d.source == CaretProbeSource::kCursorFallback);
  EXPECT_EQ(d.rect.left, kCursorRect.left);
}

TEST(CaretPositioning, NoLayoutIsNotReportedAsPlainNotext) {
  // TS_E_NOLAYOUT 是**正常状态**（首帧、滚动中），必须与"调用失败"分开。
  FakeContext context;
  context.mode = TextExtMode::kNoLayout;
  FakeFallback fallback;
  const CaretDiagnostics d = Resolve(&context, false, CaretPolicy(), &fallback);
  EXPECT_TRUE(d.status == CaretProbeStatus::kNoLayout);
  EXPECT_TRUE(d.reason == CaretFailureReason::kNoLayout);
  EXPECT_TRUE(std::string(CaretFailureReasonName(d.reason)) ==
              "notext-nolayout");
}

TEST(CaretPositioning, OtherTextExtFailureIsPlainNotext) {
  FakeContext context;
  context.mode = TextExtMode::kOtherFailure;
  FakeFallback fallback;
  const CaretDiagnostics d = Resolve(&context, false, CaretPolicy(), &fallback);
  EXPECT_TRUE(d.reason == CaretFailureReason::kTextExtFailed);
  EXPECT_TRUE(std::string(CaretFailureReasonName(d.reason)) == "notext");
  // 原始 HRESULT 必须留下来。
  EXPECT_TRUE(d.ext_hr == TF_E_NOLOCK);
}

// ===========================================================================
// 三、阶段一的三条关键规则
// ===========================================================================

TEST(CaretPositioning, NoLayoutKeepsVisibleWindowInPlace) {
  // 规则 1：窗口已经显示时，失去文字锚点 **不能** 跳到鼠标位置。
  FakeContext context;
  context.mode = TextExtMode::kNoLayout;
  FakeFallback fallback;
  const CaretDiagnostics d = Resolve(&context, true, CaretPolicy(), &fallback);
  EXPECT_TRUE(d.decision == CaretDecision::kKeepCurrent);
  EXPECT_FALSE(d.rect_usable);
  EXPECT_EQ(fallback.cursor_calls, 0);
  EXPECT_EQ(fallback.hwnd_calls, 0);
}

TEST(CaretPositioning, NoLayoutUsesHwndCaretBeforeCursor) {
  // 规则 2：首次显示、没有可靠锚点时，回退顺序是 hwnd 插入符 → 鼠标。
  FakeContext context;
  context.mode = TextExtMode::kNoLayout;
  FakeFallback fallback;
  fallback.has_hwnd = true;
  const CaretDiagnostics d = Resolve(&context, false, CaretPolicy(), &fallback);
  EXPECT_TRUE(d.decision == CaretDecision::kPlace);
  EXPECT_TRUE(d.source == CaretProbeSource::kHwndCaret);
  EXPECT_EQ(d.rect.left, kHwndRect.left);
  EXPECT_EQ(fallback.cursor_calls, 0);
}

TEST(CaretPositioning, HiddenWindowWithoutHwndCaretFallsBackToCursor) {
  FakeContext context;
  context.mode = TextExtMode::kNoLayout;
  FakeFallback fallback;
  fallback.has_hwnd = false;
  const CaretDiagnostics d = Resolve(&context, false, CaretPolicy(), &fallback);
  EXPECT_TRUE(d.source == CaretProbeSource::kCursorFallback);
  EXPECT_TRUE(d.decision == CaretDecision::kPlace);
  EXPECT_EQ(fallback.cursor_calls, 1);
}

TEST(CaretPositioning, DisconnectedHidesWindow) {
  // 规则 3：context 已不在文档栈上 → 收起，不留残窗。与窗口是否可见无关。
  FakeContext context;
  context.mode = TextExtMode::kDisconnected;
  FakeFallback fallback;
  for (const bool visible : {false, true}) {
    const CaretDiagnostics d =
        Resolve(&context, visible, CaretPolicy(), &fallback);
    EXPECT_TRUE(d.status == CaretProbeStatus::kDisconnected);
    EXPECT_TRUE(d.reason == CaretFailureReason::kDisconnected);
    EXPECT_TRUE(d.decision == CaretDecision::kHide);
  }
  EXPECT_EQ(fallback.cursor_calls, 0);
}

// ===========================================================================
// 四、会话与视图层面的失败（旧日志里与 notext 混在一起的那两类）
// ===========================================================================

TEST(CaretPositioning, SessionRejectedIsNotReportedAsNotext) {
  FakeContext context;
  context.reject_session = true;
  FakeFallback fallback;
  const CaretDiagnostics d = Resolve(&context, true, CaretPolicy(), &fallback);
  EXPECT_TRUE(d.reason == CaretFailureReason::kSessionRejected);
  EXPECT_TRUE(std::string(CaretFailureReasonName(d.reason)) ==
              "session-rejected");
  // 会话被拒时探测代码一行都没跑：不能报告成"没有选区"或"没布局"。
  EXPECT_EQ(context.do_edit_session_count, 0);
  // apply 保持 E_PENDING —— 正是"从未执行"的语义（不是 E_FAIL，也不是 S_OK）。
  EXPECT_TRUE(d.apply_hr == E_PENDING);
  EXPECT_TRUE(d.request_hr == S_OK);
  // 拒绝码必须落在 session_hr：RequestEditSession 成功返回 S_OK，
  // 真正的 TF_E_SYNCHRONOUS 只出现在 *phrSession 里。
  EXPECT_TRUE(d.session_hr == TF_E_SYNCHRONOUS);
  // 窗口已显示 → 保持原位。
  EXPECT_TRUE(d.decision == CaretDecision::kKeepCurrent);
}

// L2：会话码不能丢。只记 request_hr 会让"会话被拒"永远显示 0x00000000。
TEST(CaretPositioning, SessionRejectionKeepsRawSessionCode) {
  FakeContext context;
  context.reject_session = true;
  FakeFallback fallback;
  const CaretDiagnostics d = Resolve(&context, false, CaretPolicy(), &fallback);
  EXPECT_TRUE(d.request_hr == S_OK);        // 请求本身是成功的
  EXPECT_TRUE(d.session_hr != S_OK);        // 有信息量的是这一条
  EXPECT_TRUE(d.session_hr == TF_E_SYNCHRONOUS);
}

// L2：请求阶段就失败时，session_hr 与 request_hr 都应是失败码，
// 不允许其中一个是 S_OK 让人误判成"受理了但没执行"。
TEST(CaretPositioning, RequestFailurePropagatesBothCodes) {
  FakeContext context;
  context.fail_request = true;
  FakeFallback fallback;
  const CaretDiagnostics d = Resolve(&context, false, CaretPolicy(), &fallback);
  EXPECT_TRUE(FAILED(d.request_hr));
  EXPECT_TRUE(d.reason == CaretFailureReason::kSessionRejected);
}

// ── L2 统计口径 ─────────────────────────────────────────────
// 这些用例固定"分母与分子怎么数"，防止分析脚本与代码各算一套。

TEST(CaretTally, CountsAttemptsAndSuccesses) {
  CaretTally tally;
  CaretDiagnostics ok;
  ok.reason = CaretFailureReason::kNone;
  ok.status = CaretProbeStatus::kOk;
  ok.decision = CaretDecision::kPlace;
  ok.source = CaretProbeSource::kTextExt;
  AccumulateCaretTally(&tally, ok);
  AccumulateCaretTally(&tally, ok);
  EXPECT_EQ(tally.attempts, 2u);
  EXPECT_EQ(tally.ok, 2u);
  EXPECT_EQ(tally.placed, 2u);
  EXPECT_EQ(tally.cursor_fallback, 0u);
  EXPECT_EQ(tally.show_failed, 0u);
}

TEST(CaretTally, ClippedIsCountedSeparatelyFromOk) {
  CaretTally tally;
  CaretDiagnostics d;
  d.reason = CaretFailureReason::kNone;
  d.status = CaretProbeStatus::kClipped;
  d.decision = CaretDecision::kPlace;
  d.source = CaretProbeSource::kTextExt;
  AccumulateCaretTally(&tally, d);
  EXPECT_EQ(tally.attempts, 1u);
  EXPECT_EQ(tally.ok, 0u);
  EXPECT_EQ(tally.clipped, 1u);
}

// 已显示 + 无锚点 = 保持原位：这是阶段一的核心行为，必须与"首次兜底"分开数。
TEST(CaretTally, KeepCurrentIsNotCountedAsShowFailure) {
  CaretTally tally;
  CaretDiagnostics d;
  d.reason = CaretFailureReason::kNoLayout;
  d.status = CaretProbeStatus::kNoLayout;
  d.decision = CaretDecision::kKeepCurrent;
  d.source = CaretProbeSource::kNone;
  d.window_visible = true;
  AccumulateCaretTally(&tally, d);
  EXPECT_EQ(tally.no_layout, 1u);
  EXPECT_EQ(tally.kept, 1u);
  EXPECT_EQ(tally.show_failed, 0u);
  EXPECT_EQ(tally.cursor_fallback, 0u);
}

// 首次显示就落到鼠标：用户能看见的兜底，单独计数。
TEST(CaretTally, FirstShowCursorFallbackIsCountedAsShowFailure) {
  CaretTally tally;
  CaretDiagnostics d;
  d.reason = CaretFailureReason::kTextExtFailed;
  d.status = CaretProbeStatus::kFailed;
  d.decision = CaretDecision::kPlace;
  d.source = CaretProbeSource::kCursorFallback;
  d.window_visible = false;
  AccumulateCaretTally(&tally, d);
  EXPECT_EQ(tally.notext, 1u);
  EXPECT_EQ(tally.cursor_fallback, 1u);
  EXPECT_EQ(tally.show_failed, 1u);
  EXPECT_EQ(tally.kept, 0u);
}

// 每个原因只进一个桶：总数必须等于 attempts。
TEST(CaretTally, ReasonBucketsSumToAttempts) {
  CaretTally tally;
  const CaretFailureReason reasons[] = {
      CaretFailureReason::kNone,          CaretFailureReason::kNoContext,
      CaretFailureReason::kSessionRejected, CaretFailureReason::kNoView,
      CaretFailureReason::kNoSelection,   CaretFailureReason::kNoLayout,
      CaretFailureReason::kTextExtFailed, CaretFailureReason::kEmptyRect,
      CaretFailureReason::kClippedRejected, CaretFailureReason::kDisconnected};
  for (CaretFailureReason reason : reasons) {
    CaretDiagnostics d;
    d.reason = reason;
    AccumulateCaretTally(&tally, d);
  }
  const unsigned sum = tally.ok + tally.clipped + tally.clipped_rejected +
                       tally.no_context + tally.session_rejected +
                       tally.no_view + tally.no_selection + tally.no_layout +
                       tally.notext + tally.empty_rect + tally.disconnected;
  EXPECT_EQ(sum, tally.attempts);
  EXPECT_EQ(tally.attempts, 10u);
}

TEST(CaretPositioning, RequestFailureIsReported) {
  FakeContext context;
  context.fail_request = true;
  FakeFallback fallback;
  const CaretDiagnostics d = Resolve(&context, false, CaretPolicy(), &fallback);
  EXPECT_TRUE(d.reason == CaretFailureReason::kSessionRejected);
  EXPECT_TRUE(d.request_hr == E_FAIL);
  // 未显示且拿不到锚点 → 仍要给它一个位置（鼠标），不是留空。
  EXPECT_TRUE(d.decision == CaretDecision::kPlace);
  EXPECT_TRUE(d.source == CaretProbeSource::kCursorFallback);
}

TEST(CaretPositioning, NoViewIsItsOwnReason) {
  FakeContext context;
  context.has_view = false;
  FakeFallback fallback;
  const CaretDiagnostics d = Resolve(&context, true, CaretPolicy(), &fallback);
  EXPECT_TRUE(d.status == CaretProbeStatus::kNoView);
  EXPECT_TRUE(d.reason == CaretFailureReason::kNoView);
  EXPECT_EQ(context.view_calls, 1);
  EXPECT_TRUE(d.decision == CaretDecision::kKeepCurrent);
}

TEST(CaretPositioning, NoSelectionIsItsOwnReason) {
  FakeContext context;
  context.has_selection = false;
  FakeFallback fallback;
  const CaretDiagnostics d = Resolve(&context, true, CaretPolicy(), &fallback);
  EXPECT_TRUE(d.reason == CaretFailureReason::kNoSelection);
  EXPECT_TRUE(std::string(CaretFailureReasonName(d.reason)) == "no-selection");
}

TEST(CaretPositioning, NullContextIsItsOwnReason) {
  FakeFallback fallback;
  const CaretDiagnostics d =
      ResolveCaretAnchor(nullptr, nullptr, 0x1234, true, CaretPolicy(),
                         &fallback);
  EXPECT_TRUE(d.reason == CaretFailureReason::kNoContext);
  EXPECT_TRUE(d.decision == CaretDecision::kKeepCurrent);  // 窗口已显示：不动
}

// ===========================================================================
// 五、只读会话与可观测性
// ===========================================================================

TEST(CaretPositioning, ProbeRequestsReadOnlySyncSession) {
  // 探测必须是只读：既有的两个写操作才用 READWRITE。
  // TF_ES_READWRITE(0x6) 包含 TF_ES_READ(0x2)，判"只读"要整段相等比较。
  FakeContext context;
  FakeFallback fallback;
  Resolve(&context, false, CaretPolicy(), &fallback);
  EXPECT_EQ(context.request_count, 1);
  EXPECT_EQ(context.last_flags & static_cast<DWORD>(TF_ES_SYNC),
            static_cast<DWORD>(TF_ES_SYNC));
  EXPECT_EQ(context.last_flags & static_cast<DWORD>(TF_ES_READWRITE),
            static_cast<DWORD>(TF_ES_READ));
  // 同步会话必须真的执行到探测体（否则下面所有断言都没有意义）。
  EXPECT_EQ(context.do_edit_session_count, 1);
}

TEST(CaretPositioning, EveryReasonHasDistinctName) {
  const CaretFailureReason all[] = {
      CaretFailureReason::kNone,
      CaretFailureReason::kNoContext,
      CaretFailureReason::kSessionRejected,
      CaretFailureReason::kNoView,
      CaretFailureReason::kNoSelection,
      CaretFailureReason::kNoLayout,
      CaretFailureReason::kTextExtFailed,
      CaretFailureReason::kEmptyRect,
      CaretFailureReason::kClippedRejected,
      CaretFailureReason::kDisconnected};
  for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); ++i) {
    const char* name = CaretFailureReasonName(all[i]);
    EXPECT_TRUE(name != nullptr);
    EXPECT_TRUE(name[0] != '\0');
    EXPECT_FALSE(std::string(name) == "unknown");
    for (size_t j = i + 1; j < sizeof(all) / sizeof(all[0]); ++j) {
      EXPECT_FALSE(std::string(name) == CaretFailureReasonName(all[j]));
    }
  }
}

TEST(CaretPositioning, DiagnosticTagsAreStable) {
  // 任务书点名的四个原因码必须落在固定标签上 —— 统计脚本按这些字符串分组，
  // 改名字等于让历史日志失去可比性。这条测试就是那道闸。
  EXPECT_TRUE(std::string(CaretDiagnosticTag(CaretFailureReason::kTextExtFailed)) ==
              "caret-notext");
  EXPECT_TRUE(
      std::string(CaretDiagnosticTag(CaretFailureReason::kClippedRejected)) ==
      "caret-clipped-rejected");
  EXPECT_TRUE(
      std::string(CaretDiagnosticTag(CaretFailureReason::kSessionRejected)) ==
      "caret-session-rejected");
  EXPECT_TRUE(std::string(CaretDiagnosticTag(CaretFailureReason::kNoView)) ==
              "caret-no-view");
  // 其余三类同样独立，不与上面合并。
  EXPECT_TRUE(std::string(CaretDiagnosticTag(CaretFailureReason::kNoLayout)) ==
              "caret-notext-nolayout");
  EXPECT_TRUE(std::string(CaretDiagnosticTag(CaretFailureReason::kEmptyRect)) ==
              "caret-empty-rect");
  EXPECT_TRUE(
      std::string(CaretDiagnosticTag(CaretFailureReason::kDisconnected)) ==
      "caret-disconnected");
  EXPECT_TRUE(std::string(CaretDiagnosticTag(CaretFailureReason::kNoContext)) ==
              "caret-no-context");
  EXPECT_TRUE(
      std::string(CaretDiagnosticTag(CaretFailureReason::kNoSelection)) ==
      "caret-no-selection");
}

// ===========================================================================
// 六、窗口层：矩形确实被应用，且窗口永不真正显示
//    （需要 FOCUS_TEST_NO_SHOW，否则这些用例会真的把窗口弹到屏幕上 → 跳过）
// ===========================================================================

#if defined(FOCUS_TEST_NO_SHOW)

TEST(CaretPositioning, ShowNeverReachesShowWindow) {
  CandidateWindow window;
  EXPECT_TRUE(window.Create(::GetModuleHandleW(nullptr), nullptr));
  if (!window.alive()) {
    SKIP("候选窗创建失败（无窗口站/桌面权限）");
    return;
  }
  window.Show(true);
  // 状态照常推进，但屏幕上不能出现窗口。
  EXPECT_TRUE(window.visible());
  EXPECT_EQ(::IsWindowVisible(window.handle()), 0);
  window.Show(false);
  EXPECT_FALSE(window.visible());
  window.Destroy();
}

TEST(CaretPositioning, ResolvedRectIsAppliedToWindow) {
  CandidateWindow window;
  EXPECT_TRUE(window.Create(::GetModuleHandleW(nullptr), nullptr));
  if (!window.alive()) {
    SKIP("候选窗创建失败（无窗口站/桌面权限）");
    return;
  }

  FakeContext left_context;
  left_context.rect = RECT{120, 130, 122, 150};
  FakeFallback fallback;
  const CaretDiagnostics left =
      Resolve(&left_context, false, CaretPolicy(), &fallback);
  EXPECT_TRUE(left.decision == CaretDecision::kPlace);

  window.PositionAtCaret(left.rect, WindowPlacement::kAuto);
  RECT after_left{};
  ::GetWindowRect(window.handle(), &after_left);

  FakeContext right_context;
  right_context.rect = RECT{820, 560, 822, 580};
  const CaretDiagnostics right =
      Resolve(&right_context, false, CaretPolicy(), &fallback);
  EXPECT_TRUE(right.decision == CaretDecision::kPlace);

  window.PositionAtCaret(right.rect, WindowPlacement::kAuto);
  RECT after_right{};
  ::GetWindowRect(window.handle(), &after_right);

  // 决策产出的矩形确实驱动了窗口位置：更靠右下的锚点 → 窗口更靠右下。
  EXPECT_TRUE(after_right.left > after_left.left);
  EXPECT_TRUE(after_right.top > after_left.top);
  // 全程不得真正显示。
  EXPECT_EQ(::IsWindowVisible(window.handle()), 0);
  window.Destroy();
}

#endif  // FOCUS_TEST_NO_SHOW
