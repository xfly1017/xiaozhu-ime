// tests/test_caret_anchor.cpp — 候选窗锚点分类与放置决策
//
// 这组测试固定三件过去靠"在真实宿主里试"的事情：
//   1. 无布局（TS_E_NOLAYOUT）、空矩形（S_OK + {0,0,0,0}）、被裁剪
//      （pfClipped=TRUE）、context 断开，四种形态必须能区分开；
//   2. 候选窗已经显示时，布局暂不可用**不能**把窗口甩到鼠标位置；
//   3. context 失效时必须收起，而不是留一个过时的残窗。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include "tests/test_framework.h"
#include "tsf/CaretAnchor.h"

using namespace focus;

namespace {
const RECT kLine{100, 200, 102, 220};  // 正常的一行文字（1 像素宽是合法的）
const RECT kEmpty{0, 0, 0, 0};
}  // namespace

// ---------------------------------------------------------------------------
// 分类：四种失败形态必须彼此区分
// ---------------------------------------------------------------------------

TEST(CaretAnchor, NoLayoutIsItsOwnState) {
  const auto status = ClassifyTextExt(TF_E_NOLAYOUT, FALSE, kEmpty);
  EXPECT_TRUE(status == CaretProbeStatus::kNoLayout);
  EXPECT_FALSE(CaretProbeResolved(status));
  // SDK 里 TS_E_NOLAYOUT 与 TF_E_NOLAYOUT 是同一个值；
  // 若将来某个 SDK 改了其中之一，这条断言会立刻暴露。
  EXPECT_EQ(TF_E_NOLAYOUT, TS_E_NOLAYOUT);
}

TEST(CaretAnchor, EmptyRectIsNotNoLayout) {
  // 微软文档：最小化或文本不可见时返回 S_OK 且 prc={0,0,0,0}。
  const auto status = ClassifyTextExt(S_OK, FALSE, kEmpty);
  EXPECT_TRUE(status == CaretProbeStatus::kEmptyRect);
  EXPECT_FALSE(status == CaretProbeStatus::kNoLayout);
}

TEST(CaretAnchor, ClippedRectIsStillUsable) {
  const auto status = ClassifyTextExt(S_OK, TRUE, kLine);
  EXPECT_TRUE(status == CaretProbeStatus::kClipped);
  EXPECT_TRUE(CaretProbeResolved(status));  // 可作锚点
}

TEST(CaretAnchor, NormalRectIsOk) {
  EXPECT_TRUE(ClassifyTextExt(S_OK, FALSE, kLine) == CaretProbeStatus::kOk);
}

TEST(CaretAnchor, DisconnectedIsItsOwnState) {
  EXPECT_TRUE(ClassifyTextExt(TF_E_DISCONNECTED, FALSE, kLine) ==
              CaretProbeStatus::kDisconnected);
}

TEST(CaretAnchor, BadCookieIsFailureNotDisconnect) {
  EXPECT_TRUE(ClassifyTextExt(TF_E_NOLOCK, FALSE, kLine) ==
              CaretProbeStatus::kFailed);
  EXPECT_TRUE(ClassifyTextExt(E_FAIL, FALSE, kLine) ==
              CaretProbeStatus::kFailed);
}

TEST(CaretAnchor, InvertedRectIsRejected) {
  const RECT inverted{200, 300, 100, 200};
  EXPECT_TRUE(ClassifyTextExt(S_OK, FALSE, inverted) ==
              CaretProbeStatus::kEmptyRect);
}

TEST(CaretAnchor, OnePixelCaretIsUsable) {
  // 插入符矩形只有 1 像素宽，不能因为"太窄"被判无效。
  EXPECT_TRUE(IsUsableCaretRect(RECT{10, 10, 11, 30}));
  // 零宽但高度为正：合法插入符（R-1 修正点，见下一条用例）。
  EXPECT_TRUE(IsUsableCaretRect(RECT{10, 10, 10, 30}));
  EXPECT_FALSE(IsUsableCaretRect(RECT{10, 30, 11, 30}));  // 零高无效
}

TEST(CaretAnchor, ZeroWidthCaretKeepsTextAnchor) {
  // R-1：阶段一初版要求 right > left，会把 GetTextExt 返回的零宽插入符
  // 判成 kEmptyRect，于是这些宿主被降级到 hwndCaret / 鼠标兜底——
  // 正是"候选窗跳位"的一种来源。修正后零宽 + 高度为正即视为拿到锚点。
  const RECT zero_width{400, 300, 400, 320};
  EXPECT_TRUE(IsUsableCaretRect(zero_width));
  EXPECT_TRUE(ClassifyTextExt(S_OK, FALSE, zero_width) == CaretProbeStatus::kOk);
  EXPECT_TRUE(ClassifyTextExt(S_OK, TRUE, zero_width) ==
              CaretProbeStatus::kClipped);
  EXPECT_TRUE(DecideAfterPrimaryProbe(CaretProbeStatus::kOk, true) ==
              CaretDecision::kPlace);

  // 但 {0,0,0,0} 必须仍然被拒 —— 它是"最小化/文本不可见"，不是插入符。
  EXPECT_FALSE(IsUsableCaretRect(kEmpty));
  EXPECT_TRUE(ClassifyTextExt(S_OK, FALSE, kEmpty) ==
              CaretProbeStatus::kEmptyRect);

  // 左右倒置（right < left）依旧无效。
  EXPECT_FALSE(IsUsableCaretRect(RECT{500, 300, 400, 320}));
}

// ---------------------------------------------------------------------------
// 决策：可见时不跳位、失效时收起
// ---------------------------------------------------------------------------

TEST(CaretAnchor, NoLayoutKeepsVisibleWindowInPlace) {
  // 修复前：TF_E_NOLAYOUT 被当作普通失败，一路退到鼠标位置 →
  // 候选窗在滚动/首帧时突然出现在鼠标旁边。修复后保持原位。
  EXPECT_TRUE(DecideAfterPrimaryProbe(CaretProbeStatus::kNoLayout, true) ==
              CaretDecision::kKeepCurrent);
}

TEST(CaretAnchor, NoLayoutFallsBackWhenWindowHidden) {
  // 窗口本来就没显示：此时回退到 hwndCaret / 鼠标不会造成视觉跳变，
  // 反而能让它出现在合理位置。
  EXPECT_TRUE(DecideAfterPrimaryProbe(CaretProbeStatus::kNoLayout, false) ==
              CaretDecision::kTryFallback);
  EXPECT_TRUE(DecideAfterPrimaryProbe(CaretProbeStatus::kEmptyRect, false) ==
              CaretDecision::kTryFallback);
  EXPECT_TRUE(DecideAfterPrimaryProbe(CaretProbeStatus::kNoView, false) ==
              CaretDecision::kTryFallback);
  EXPECT_TRUE(DecideAfterPrimaryProbe(CaretProbeStatus::kFailed, false) ==
              CaretDecision::kTryFallback);
}

TEST(CaretAnchor, EmptyRectKeepsVisibleWindowInPlace) {
  EXPECT_TRUE(DecideAfterPrimaryProbe(CaretProbeStatus::kEmptyRect, true) ==
              CaretDecision::kKeepCurrent);
  EXPECT_TRUE(DecideAfterPrimaryProbe(CaretProbeStatus::kNoSelection, true) ==
              CaretDecision::kKeepCurrent);
}

TEST(CaretAnchor, UsableRectAlwaysPlaces) {
  EXPECT_TRUE(DecideAfterPrimaryProbe(CaretProbeStatus::kOk, true) ==
              CaretDecision::kPlace);
  EXPECT_TRUE(DecideAfterPrimaryProbe(CaretProbeStatus::kOk, false) ==
              CaretDecision::kPlace);
  // 被裁剪也算拿到锚点：贴住可见部分，仍优于贴鼠标。
  EXPECT_TRUE(DecideAfterPrimaryProbe(CaretProbeStatus::kClipped, true) ==
              CaretDecision::kPlace);
}

TEST(CaretAnchor, DisconnectedHidesWindow) {
  // context 不在文档栈上了：留着窗口就是残窗，与是否可见无关。
  EXPECT_TRUE(DecideAfterPrimaryProbe(CaretProbeStatus::kDisconnected, true) ==
              CaretDecision::kHide);
  EXPECT_TRUE(DecideAfterPrimaryProbe(CaretProbeStatus::kDisconnected, false) ==
              CaretDecision::kHide);
}

TEST(CaretAnchor, FallbackNeverYanksVisibleWindowToCursor) {
  // 回退链拿不到锚点、窗口已显示 → 不动（修复前会跳到鼠标位置）。
  EXPECT_TRUE(DecideAfterFallback(false, true) == CaretDecision::kKeepCurrent);
  // 窗口未显示 → 允许用鼠标位置作为初值。
  EXPECT_TRUE(DecideAfterFallback(false, false) == CaretDecision::kPlace);
  EXPECT_TRUE(DecideAfterFallback(true, true) == CaretDecision::kPlace);
  EXPECT_TRUE(DecideAfterFallback(true, false) == CaretDecision::kPlace);
}

TEST(CaretAnchor, EveryStatusHasADiagnosticName) {
  const CaretProbeStatus all[] = {
      CaretProbeStatus::kOk,        CaretProbeStatus::kClipped,
      CaretProbeStatus::kEmptyRect, CaretProbeStatus::kNoLayout,
      CaretProbeStatus::kDisconnected, CaretProbeStatus::kNoView,
      CaretProbeStatus::kNoSelection, CaretProbeStatus::kFailed};
  for (const auto status : all) {
    const char* name = CaretProbeStatusName(status);
    EXPECT_TRUE(name != nullptr);
    EXPECT_TRUE(name[0] != '\0');
    EXPECT_FALSE(std::string(name) == "unknown");
  }
}
