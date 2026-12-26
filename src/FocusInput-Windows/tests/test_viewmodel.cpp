// tests/test_viewmodel.cpp — 候选视图模型与统一键码转换的自动化测试
//
// ⚠️ 本文件测的是**纯逻辑**（CandidateListViewModel / InputKey），
//    用的是**假数据**，不接 librime。
//    真实引擎链路由 focus_rime_tests.exe 与 focus_ime_demo.exe 覆盖。
//    两者的分工在文件末尾「覆盖矩阵」里说明。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include "tests/test_framework.h"

#include <string>
#include <vector>

#include "engine/KeySymMap.h"
#include "input/InputKey.h"
#include "ui/CandidateListViewModel.h"
#include "ui/CandidateWindow.h"
#include "tsf/FocusKeyMap.h"

#include <windows.h>  // VK_* 常量（FocusKeyMap 公开依赖 InputKey）

using namespace focus;

TEST(KeyMap, IdleDigitsPassThroughButCompositionKeepsSelection) {
  for (uint32_t digit = '0'; digit <= '9'; ++digit) {
    auto key = InputKey::FromChar(digit, digit);
    EXPECT_TRUE(IsDirectNumericKey(key, false));
    EXPECT_FALSE(IsDirectNumericKey(key, true));
    key.mods = kModCtrl;
    EXPECT_FALSE(IsDirectNumericKey(key, false));
  }
  InputKey numpad;
  numpad.vkey = VK_NUMPAD1;
  numpad.scan_code = 0x4f;
  EXPECT_TRUE(IsDirectNumericKey(numpad, false));
  auto symbol = InputKey::FromChar('!', '1', kModShift);
  EXPECT_FALSE(IsDirectNumericKey(symbol, false));
  EXPECT_FALSE(IsDirectNumericKey(InputKey::FromChar('a', 'A'), false));
}

TEST(CandidateWindow, CachedLayoutsInvalidateForThemeAndCandidateChanges) {
  CandidateListViewModel model;
  EngineSnapshot snapshot;
  snapshot.composition = L"test";
  for (int i = 0; i < 40; ++i) {
    CandidateViewItem item;
    item.text = L"candidate";
    snapshot.candidates.push_back(item);
  }
  model.UpdateFromSnapshot(snapshot);
  CandidateWindow window;
  EXPECT_TRUE(window.Create(GetModuleHandleW(nullptr), nullptr));
  window.SetViewModel(&model);
  window.RequestNextPage();
  const auto wide_first = window.highlighted();
  window.RequestPrevPage();
  window.RequestNextPage();
  EXPECT_TRUE(window.highlighted() == wide_first);
  UiTheme theme = window.theme();
  theme.max_width_dip = 180;
  window.SetTheme(theme);
  while (window.active_row()) window.RequestPrevPage();
  window.RequestNextPage();
  EXPECT_TRUE(window.highlighted() < wide_first);
  snapshot.candidates.resize(1);
  snapshot.candidates[0].text = L"z";
  model.UpdateFromSnapshot(snapshot);
  window.SetViewModel(&model);
  EXPECT_TRUE(!window.expanded());
  EXPECT_TRUE(window.highlighted() == 0);
  EXPECT_TRUE(window.DisplayText(0) == L"z");
}

TEST(CandidateWindow, ExpandedRowsPreserveShortFirstRowAndLimitToSix) {
  for (int width : {250, 570, 1200}) {
    CandidateListViewModel model;
    EngineSnapshot snapshot;
    snapshot.composition = L"kaojinpingfeng";
    for (int i = 0; i < 30; ++i) {
      CandidateViewItem item;
      item.text = L"靠近屏风";
      snapshot.candidates.push_back(item);
    }
    model.UpdateFromSnapshot(snapshot);
    CandidateWindow window;
    EXPECT_TRUE(window.Create(GetModuleHandleW(nullptr), nullptr));
    UiTheme theme;
    theme.max_width_dip = width;
    window.SetTheme(theme);
    window.SetViewModel(&model);
    size_t first_count = 0;
    while (first_count < 30 && window.DisplayIndex(first_count) > 0) ++first_count;
    EXPECT_TRUE(window.RequestNextPage());
    EXPECT_TRUE(window.highlighted() == (std::min)(first_count, size_t(6)));
    EXPECT_TRUE(window.DisplayIndex(window.highlighted()) == 1);
    EXPECT_TRUE(window.PickByDisplayIndex(1));
    EXPECT_TRUE(window.DisplayIndex(window.highlighted() + 6) == 0);
    window.RequestPrevPage();
    EXPECT_TRUE(!window.expanded());
    EXPECT_TRUE(window.DisplayIndex(first_count - 1) == int(first_count));
    window.Destroy();
  }
}

TEST(CandidateWindow, PageDownHighlightsFirstItemAfterExpandedReflow) {
  for (int width : {250, 400, 570}) {
    CandidateListViewModel model;
    EngineSnapshot snapshot;
    snapshot.composition = L"tiaoliangyixiede";
    for (int i = 0; i < 30; ++i) {
      CandidateViewItem item;
      item.text = i % 3 == 0 ? L"longer candidate" : L"a";
      snapshot.candidates.push_back(item);
    }
    model.UpdateFromSnapshot(snapshot);
    CandidateWindow window;
    EXPECT_TRUE(window.Create(GetModuleHandleW(nullptr), nullptr));
    UiTheme theme;
    theme.max_width_dip = width;
    window.SetTheme(theme);
    window.SetViewModel(&model);
    for (int step = 0; step < 30; ++step) {
      EXPECT_TRUE(window.RequestNextPage());
      EXPECT_TRUE(window.expanded());
      EXPECT_TRUE(window.DisplayIndex(window.highlighted()) == 1);
      if (step == 0) EXPECT_TRUE(window.active_row() == 1);
    }
    while (window.active_row() > 0) window.MoveRow(-1);
    EXPECT_TRUE(!window.expanded());
    EXPECT_TRUE(window.DisplayIndex(0) == 1);
    window.MoveRow(-1);
    EXPECT_TRUE(!window.expanded());
    for (int step = 0; step < 30; ++step) window.MoveRow(-1);
    EXPECT_TRUE(window.active_row() == 0);
    EXPECT_TRUE(window.highlighted() == 0);
    window.Destroy();
  }
}

TEST(CandidateWindow, WidePageKeepsEveryCandidateReachable) {
  CandidateListViewModel model;
  EngineSnapshot snapshot;
  snapshot.composition = L"yichuli";
  snapshot.page_size = 9;
  snapshot.total_count = 18;
  for (uint32_t i = 0; i < 9; ++i) {
    CandidateViewItem item;
    item.text = i == 8 ? L"已" : L"较长的候选词组";
    snapshot.candidates.push_back(item);
  }
  model.UpdateFromSnapshot(snapshot);
  CandidateWindow window;
  EXPECT_TRUE(window.Create(GetModuleHandleW(nullptr), nullptr));
  UiTheme theme;
  theme.max_width_dip = 250;
  window.SetTheme(theme);
  window.SetViewModel(&model);
  RECT client{};
  GetClientRect(window.handle(), &client);
  RECT first{};
  EXPECT_TRUE(window.CandidateRect(0, &first));
  EXPECT_TRUE(!window.expanded());
  for (uint32_t i = 0; i < 9; ++i) {
    RECT rect{};
    for (int step = 0; step < 9 && !window.CandidateRect(i, &rect); ++step) window.MoveRow(1);
    GetClientRect(window.handle(), &client);
    EXPECT_TRUE(window.CandidateRect(i, &rect));
    EXPECT_TRUE(rect.left >= 0 && rect.right <= client.right);
    EXPECT_TRUE(rect.top >= 0 && rect.bottom <= client.bottom);
  }
  EXPECT_TRUE(window.expanded());
  for(int i=0;i<9 && window.DisplayIndex(8)==0;++i) window.MoveRow(1);
  EXPECT_TRUE(window.DisplayIndex(8) > 0);
  window.MoveRow(1);
  EXPECT_TRUE(window.expanded());
  for(int i=0;i<9;++i) window.MoveRow(-1);
  EXPECT_TRUE(!window.expanded());
  EXPECT_TRUE(window.active_row() == 0);
  window.Destroy();
}

TEST(CandidateWindow, LongCandidateKeepsEndsWithoutChangingCommitText) {
  CandidateListViewModel model;
  EngineSnapshot snapshot;
  snapshot.composition = L"long";
  CandidateViewItem item;
  item.text = L"这是用于验证候选完整保留前文中间省略以及后文新增文字的测试句子";
  snapshot.candidates.push_back(item);
  model.UpdateFromSnapshot(snapshot);
  CandidateWindow window;
  EXPECT_TRUE(window.Create(GetModuleHandleW(nullptr),nullptr));
  window.SetViewModel(&model);
  EXPECT_TRUE(window.DisplayText(0).find(L"…") != std::wstring::npos);
  EXPECT_TRUE(window.DisplayText(0).front() == item.text.front());
  EXPECT_TRUE(window.DisplayText(0).back() == item.text.back());
  EXPECT_TRUE(model.items()[0].text == item.text);
  window.Destroy();
}

namespace {

// 构造一条假候选（明确标记：UI 层单测用假数据）
CandidateViewItem MakeItem(const std::wstring& text, uint32_t page_index,
                          uint32_t display_index, uint32_t global_index) {
  CandidateViewItem it;
  it.text = text;
  it.comment = L"";
  it.page_index = page_index;
  it.display_index = display_index;
  it.global_index = global_index;
  it.selectable = true;
  return it;
}

// 造一份快照：texts 是**当前页**的候选，total_count 是**总数**。
// ⚠️ page > 0 时，total_count 必须 >= page*page_size + texts.size()，
//否则 ViewModel 会把 total 修正到下界（这是设计行为，见 RecomputeDerived）。
EngineSnapshot MakeSnapshot(const std::vector<std::wstring>& texts,
                            uint32_t page, uint32_t page_size,
                            uint32_t total_override = 0) {
  EngineSnapshot s;
  s.composition = L"ni hao";
  s.page_index = page;
  s.page_size = page_size;
  s.total_count = total_override != 0
                      ? total_override
                      : static_cast<uint32_t>(texts.size());
  s.schema_id = L"focus";
  for (uint32_t i = 0; i < texts.size(); ++i) {
    CandidateViewItem it = MakeItem(texts[i], i, i + 1,
                                    page * page_size + i);
    it.display_assigned = true;
    s.candidates.push_back(it);
  }
  return s;
}

}  // namespace

// ===========================================================================
// 一、统一键码转换（input/InputKey）
// ===========================================================================

TEST(InputKey, LettersAreCharacters) {
  for (char c : std::string("nihao")) {
    InputKey k;
    k.vkey = static_cast<uint32_t>(c);
    const KeyAnalysis a = AnalyzeKey(k);
    EXPECT_TRUE(a.category == KeyCategory::kCharacter);
    EXPECT_EQ(a.codepoint, static_cast<uint32_t>(c));
    EXPECT_TRUE(a.keysym == static_cast<uint32_t>(c));
    EXPECT_TRUE(a.feed_engine);
  }
}

TEST(InputKey, ShiftMakesUppercase) {
  InputKey k;
  k.vkey = 'a';
  k.mods = kModShift;
  const KeyAnalysis a = AnalyzeKey(k);
  EXPECT_EQ(a.codepoint, static_cast<uint32_t>('A'));
}

TEST(InputKey, CapsLockInvertsShift) {
  InputKey shift;
  shift.vkey = 'a';
  shift.mods = kModShift;
  InputKey caps;
  caps.vkey = 'a';
  caps.mods = kModCapsOn;
  // Shift 与 Caps 同时 → 不变换
  InputKey both;
  both.vkey = 'a';
  both.mods = kModShift | kModCapsOn;
  EXPECT_EQ(AnalyzeKey(shift).codepoint, static_cast<uint32_t>('A'));
  EXPECT_EQ(AnalyzeKey(caps).codepoint, static_cast<uint32_t>('A'));
  EXPECT_EQ(AnalyzeKey(both).codepoint, static_cast<uint32_t>('a'));
}

TEST(InputKey, BackspaceMapsToX11KeySym) {
  InputKey k;
  k.vkey = VK_BACK;  // 0x08
  const KeyAnalysis a = AnalyzeKey(k);
  EXPECT_TRUE(a.category == KeyCategory::kBackspace);
  // X11 XK_BackSpace = 0xff08，绝不能是 0x08
  EXPECT_EQ(a.keysym, static_cast<uint32_t>(0xff08));
  EXPECT_TRUE(a.feed_engine);
}

TEST(InputKey, EscapeMapsToX11KeySym) {
  InputKey k;
  k.vkey = VK_ESCAPE;  // 0x1B
  const KeyAnalysis a = AnalyzeKey(k);
  EXPECT_TRUE(a.category == KeyCategory::kCancel);
  EXPECT_EQ(a.keysym, static_cast<uint32_t>(0xff1b));
}

TEST(InputKey, ReturnMapsToX11KeySym) {
  InputKey k;
  k.vkey = VK_RETURN;  // 0x0D
  const KeyAnalysis a = AnalyzeKey(k);
  EXPECT_TRUE(a.category == KeyCategory::kCommit);
  EXPECT_EQ(a.keysym, static_cast<uint32_t>(0xff0d));
}

// ⚠️ 这是 G3-A1 的回归防护：歧义区间必须按主键盘优先，
// 绝不能把 'n'(0x6E) 当成小键盘键。
TEST(InputKey, AmbiguousRangeIsMainKeyboardByDefault) {
  // 无扫描码、无扩展位 → 主键盘优先
  for (char c : std::string("nopqrs")) {
    InputKey k;
    k.vkey = static_cast<uint32_t>(c);
    const KeyAnalysis a = AnalyzeKey(k);
    EXPECT_TRUE(a.category == KeyCategory::kCharacter);
    EXPECT_EQ(a.keysym, static_cast<uint32_t>(c));
  }
}

// 有扫描码/扩展位时才能判定为小键盘 —— 任务书要求的「区分物理按键」。
//
// ⚠️ 注意 VK 的两段小键盘区间：
//   VK_NUMPAD0..9= 0x60..0x69（数字，**与字母 a-i 同值**）
//   VK_MULTIPLY..DIVIDE = 0x6A..0x6F（运算符，与字母 j-o 同值）
// 所以 VK_NUMPAD6(0x66) 同时是字母 'f'。仅靠 VK 无法区分，
// 必须靠扫描码/扩展位 —— 这正是本测试要证明的。
TEST(InputKey, ScanCodeDistinguishesNumpad) {
  // VK_NUMPAD6 = 0x66 = ASCII 'f'
  InputKey k;
  k.vkey = VK_NUMPAD6;
  // 无扫描码 → 主键盘优先，当作字母 f
  const KeyAnalysis as_letter = AnalyzeKey(k);
  EXPECT_TRUE(as_letter.category == KeyCategory::kCharacter);
  EXPECT_EQ(as_letter.codepoint, static_cast<uint32_t>('f'));

  // 有小键盘扫描码 + 扩展位 → 判为小键盘
  //
  // ⚠️ G3-A2-H 更正：旧测试写的是 0x4E，实测（keyaudit，MapVirtualKey）
  //    小键盘 6 的扫描码是 **0x4D**；0x4E 是小键盘 +（VK_ADD）的扫描码。
  //    旧值从未对应任何真实按键，属于用例本身的笔误，已按实测值修正。
  k.scan_code = ::MapVirtualKeyA(VK_NUMPAD6, MAPVK_VK_TO_VSC) & 0xFF;
  k.extended_key = true;
  const KeyAnalysis a = AnalyzeKey(k);
  EXPECT_TRUE(a.category == KeyCategory::kNumpad);
  // ⚠️ G3-A2-H 更正：小键盘数字在 X11 里是**专用** keysym
  //    XK_KP_6 = 0xffb6（keysymdef.h:238），**不是** ASCII '6'(0x36)。
  //    旧断言 keysym=='6' 本身是错的：ASCII '6' 会让 librime 把它
  //    当成「选择第 6 个候选」，而不是小键盘 6。
  EXPECT_EQ(a.keysym, static_cast<uint32_t>(0xffb6));
}

// 运算符区（0x6A-0x6F）与字母 j-o 同值，同样只能靠扫描码区分
TEST(InputKey, ScanCodeDistinguishesNumpadOperators) {
  // VK_MULTIPLY = 0x6A = 'j'
  InputKey k;
  k.vkey = VK_MULTIPLY;
  EXPECT_TRUE(AnalyzeKey(k).category == KeyCategory::kCharacter);

  // ⚠️ G3-A2-H 更正：旧测试写的是 0x6A —— 但 0x6A 是 VK 值不是扫描码，
  //    实测小键盘 * 的扫描码是 **0x37**。0x6A 从不对应任何真实扫描码，
  //    旧用例等于在测一个不存在的键。已按实测值修正，并加了反向断言。
  k.scan_code = ::MapVirtualKeyA(VK_MULTIPLY, MAPVK_VK_TO_VSC) & 0xFF;
  k.extended_key = true;
  const KeyAnalysis a = AnalyzeKey(k);
  EXPECT_TRUE(a.category == KeyCategory::kNumpad);
  EXPECT_EQ(a.keysym, static_cast<uint32_t>(0xffaa));  // XK_KP_Multiply

  // 反向防护：把扫描码写成 0x6A（旧用例的错误值）时**不应**判成小键盘，
  // 因为 0x6A 不是任何真实扫描码 → 保持主键盘优先（字母 j）。
  InputKey bogus;
  bogus.vkey = VK_MULTIPLY;
  bogus.scan_code = 0x6A;
  bogus.extended_key = true;
  EXPECT_TRUE(AnalyzeKey(bogus).category == KeyCategory::kCharacter);
}

TEST(InputKey, FunctionKeysNeedScanCode) {
  InputKey k;
  k.vkey = VK_F1;  // 0x70 == 'p'
  // 无扫描码 → 视为字母 p
  EXPECT_TRUE(AnalyzeKey(k).category == KeyCategory::kCharacter);

  k.scan_code = 0x3B;  // F1 的扫描码
  const KeyAnalysis a = AnalyzeKey(k);
  EXPECT_TRUE(a.category == KeyCategory::kFunction);
  EXPECT_EQ(a.keysym, static_cast<uint32_t>(0xffbe));
}

TEST(InputKey, DigitsSelectCandidates) {
  InputKey k;
  k.vkey = '3';
  const KeyAnalysis a = AnalyzeKey(k);
  EXPECT_TRUE(a.category == KeyCategory::kSelectCandidate);
  EXPECT_EQ(a.select_display_index, 3u);
}

TEST(InputKey, DigitZeroIsNotCandidate) {
  InputKey k;
  k.vkey = '0';
  const KeyAnalysis a = AnalyzeKey(k);
  // 0 不是候选序号，应按普通字符处理
  EXPECT_FALSE(a.category == KeyCategory::kSelectCandidate);
}

TEST(InputKey, ShiftSpaceTogglesChinese) {
  InputKey k;
  k.vkey = VK_SPACE;
  k.mods = kModShift;
  const KeyAnalysis a = AnalyzeKey(k);
  EXPECT_TRUE(a.category == KeyCategory::kToggle);
  EXPECT_FALSE(a.feed_engine);
}

TEST(InputKey, CtrlSpaceTogglesChinese) {
  InputKey k;
  k.vkey = VK_SPACE;
  k.mods = kModCtrl;
  const KeyAnalysis a = AnalyzeKey(k);
  EXPECT_TRUE(a.category == KeyCategory::kToggle);
}

TEST(InputKey, PlainSpaceCommits) {
  InputKey k;
  k.vkey = VK_SPACE;
  const KeyAnalysis a = AnalyzeKey(k);
  EXPECT_TRUE(a.category == KeyCategory::kCommit);
  EXPECT_EQ(a.keysym, static_cast<uint32_t>(' '));
}

TEST(InputKey, OemKeysArePunctuationAndPage) {
  // ⚠️ 契约变更（G4-a）：分号/单引号不再是中英切换键，
  //    而是带 keysym 的普通标点，交给 librime punctuator 决定全角/半角。
  InputKey semi;
  semi.vkey = VK_OEM_1;
  const KeyAnalysis semi_a = AnalyzeKey(semi);
  EXPECT_TRUE(semi_a.category == KeyCategory::kCharacter);
  EXPECT_EQ(semi_a.keysym, static_cast<uint32_t>(0x3b));
  EXPECT_TRUE(semi_a.feed_engine);

  InputKey quote;
  quote.vkey = VK_OEM_4;
  const KeyAnalysis quote_a = AnalyzeKey(quote);
  EXPECT_TRUE(quote_a.category == KeyCategory::kCharacter);
  EXPECT_EQ(quote_a.keysym, static_cast<uint32_t>(0x5b));

  // Shift 下的同一物理键必须给出另一个字符（; → :，[ → {）。
  InputKey colon;
  colon.vkey = VK_OEM_1;
  colon.mods = kModShift;
  EXPECT_EQ(AnalyzeKey(colon).keysym, static_cast<uint32_t>(0x3a));

  InputKey brace;
  brace.vkey = VK_OEM_4;
  brace.mods = kModShift;
  EXPECT_EQ(AnalyzeKey(brace).keysym, static_cast<uint32_t>(0x7b));

  // 逗号句号也要进引擎，否则中文模式下打出来仍是英文标点。
  InputKey comma;
  comma.vkey = VK_OEM_COMMA;
  const KeyAnalysis comma_a = AnalyzeKey(comma);
  EXPECT_TRUE(comma_a.category == KeyCategory::kCharacter);
  EXPECT_EQ(comma_a.keysym, static_cast<uint32_t>(0x2c));
  EXPECT_TRUE(comma_a.feed_engine);

  InputKey period;
  period.vkey = VK_OEM_PERIOD;
  EXPECT_EQ(AnalyzeKey(period).keysym, static_cast<uint32_t>(0x2e));

  // - 和 = 已归还给字符（2026-10-26 对齐微信输入法）：
  // 有候选窗时由 schema 的 key_binder 翻页，没候选时输出原字符。
  InputKey minus;
  minus.vkey = VK_OEM_MINUS;
  const KeyAnalysis minus_a = AnalyzeKey(minus);
  EXPECT_TRUE(minus_a.category == KeyCategory::kCharacter);
  EXPECT_EQ(minus_a.keysym, static_cast<uint32_t>(0x2d));
  EXPECT_TRUE(minus_a.feed_engine);

  InputKey plus;
  plus.vkey = VK_OEM_PLUS;
  const KeyAnalysis plus_a = AnalyzeKey(plus);
  EXPECT_TRUE(plus_a.category == KeyCategory::kCharacter);
  EXPECT_EQ(plus_a.keysym, static_cast<uint32_t>(0x3d));

  // Shift 形态：_ 出破折号、+ 出加号，都靠 punctuator 靠 keysym 匹配。
  InputKey under;
  under.vkey = VK_OEM_MINUS;
  under.mods = kModShift;
  EXPECT_EQ(AnalyzeKey(under).keysym, static_cast<uint32_t>(0x5f));

  InputKey plus_shift;
  plus_shift.vkey = VK_OEM_PLUS;
  plus_shift.mods = kModShift;
  EXPECT_EQ(AnalyzeKey(plus_shift).keysym, static_cast<uint32_t>(0x2b));
}

TEST(InputKey, ModifiersNotFedToEngine) {
  for (UINT vk : {VK_SHIFT, VK_CONTROL, VK_MENU, VK_LWIN, VK_CAPITAL}) {
    InputKey k;
    k.vkey = vk;
    const KeyAnalysis a = AnalyzeKey(k);
    EXPECT_TRUE(a.category == KeyCategory::kModifier);
    EXPECT_FALSE(a.feed_engine);
  }
}

TEST(InputKey, ExplicitCharOverridesVKey) {
  // 宿主已知字符（如 TSF 转换后）时，应以字符为准
  InputKey k = InputKey::FromChar(U'中', 0, kModNone);
  const KeyAnalysis a = AnalyzeKey(k);
  EXPECT_EQ(a.codepoint, static_cast<uint32_t>(U'中'));
  EXPECT_TRUE(a.category == KeyCategory::kCharacter);
}

TEST(InputKey, RimeMaskMatchesLibrimeBits) {
  EXPECT_EQ(ToRimeMask(kModNone), 0u);
  EXPECT_EQ(ToRimeMask(kModShift), 1u);  // kShiftMask = 1<<0
  EXPECT_EQ(ToRimeMask(kModCtrl), 4u);   // kCtrlMask  = 1<<2
  EXPECT_EQ(ToRimeMask(kModAlt), 8u);    // kAltMask   = 1<<3
  EXPECT_EQ(ToRimeMask(kModCapsOn), 2u); // kLockMask  = 1<<1
}

// ===========================================================================
//五、G3-A2-H：冲突键码回归测试（任务一）
//
// 这些断言全部来自 tools/keyaudit 的**实测**输出，
// 不是从文档抄的，也不是从旧实现反推的。
// 任何一条失败都意味着「某个物理按键被误映射」，
// 会直接表现为 nihao 少字母 / F 键插入字母 / 方向键输出 '%'。
// ===========================================================================

// ---- 1. F11/F12 的扫描码不在 [0x3B,0x44]，必须精确枚举 ----------------
// 复现缺陷：旧代码只判 [0x3B,0x44] → F11(0x57)/F12(0x58) 落回字符分支，
//          VK_F11(0x7A) 被当成字母 'z'、VK_F12(0x7B) 被当成 '{'。
// 影响：用户按F12 刷新时，组合串里会凭空多出一个字符。
TEST(InputKey, F11AndF12RecognizedByScanCode) {
  // 实测：F1-F10 扫描码 0x3B..0x44，F11=0x57，F12=0x58
  for (UINT f = VK_F1; f <= VK_F12; ++f) {
    InputKey k;
    k.vkey = f;
    k.scan_code = ::MapVirtualKeyA(f, MAPVK_VK_TO_VSC) & 0xFF;
    const KeyAnalysis a = AnalyzeKey(k);
    EXPECT_TRUE(a.category == KeyCategory::kFunction);
    // X11 keysym：F1=0xffbe … F12=0xffc9（连续）
    EXPECT_EQ(a.keysym, 0xffbeu + (f - VK_F1));
    EXPECT_EQ(a.codepoint, 0u);       // 不得产生字符
    EXPECT_FALSE(a.feed_engine);      // 不该打断组合串
  }
}

TEST(InputKey, F11F12NotTreatedAsLetters) {
  // VK_F11 == 0x7A == 'z'，VK_F12 == 0x7B == '{'
  InputKey f11;
  f11.vkey = VK_F11;
  f11.scan_code = 0x57;
  EXPECT_FALSE(AnalyzeKey(f11).category == KeyCategory::kCharacter);

  InputKey f12;
  f12.vkey = VK_F12;
  f12.scan_code = 0x58;
  const KeyAnalysis a = AnalyzeKey(f12);
  EXPECT_FALSE(a.category == KeyCategory::kCharacter);
  EXPECT_EQ(a.keysym, 0xffc9u);
}

// ---- 2. 主键盘字母 n/o/p 不得被同值功能键吞掉（G3-A1 根因的完整版）----
//
//⚠️ 关键实测（keyaudit [C]）：主键盘 'n'/'o'/'p' 的 VK 分别等于
//    VK_DECIMAL/VK_DIVIDE/VK_F1，但它们**自己的扫描码**
//    是 0x31/0x18/0x19，落在主键盘字母区，既不是 F 键区也不是小键盘区。
//    所以「只看 VK」和「只看有无扫描码」都会错 —— 必须看扫描码的**归属**。
TEST(InputKey, MainKeyboardLettersWithScanCodeStayLetters) {
  struct Case {
    char ch;
    UINT scan;
    const char* why;
  };
  //扫描码来自 keyaudit [C] 的 MapVirtualKey 反查与 set-1 表
  const Case cases[] = {
      {'n', 0x31, "n(VK=VK_DECIMAL)"},
      {'o', 0x18, "o(VK=VK_DIVIDE)"},
      {'p', 0x19, "p(VK=VK_F1)"},
      {'q', 0x10, "q(VK=VK_F2)"},
      {'r', 0x13, "r(VK=VK_F3)"},
      {'s', 0x1F, "s(VK=VK_F4)"},
      {'t', 0x14, "t(VK=VK_F5)"},
      {'u', 0x16, "u(VK=VK_F6)"},
      {'v', 0x2F, "v(VK=VK_F7)"},
      {'w', 0x11, "w(VK=VK_F8)"},
      {'x', 0x2D, "x(VK=VK_F9)"},
      {'y', 0x15, "y(VK=VK_F10)"},
      {'z', 0x2C, "z(VK=VK_F11)"},
  };
  for (const auto& c : cases) {
    InputKey k;
    k.vkey = static_cast<uint32_t>(c.ch);
    k.scan_code = c.scan;
    const KeyAnalysis a = AnalyzeKey(k);
    EXPECT_TRUE(a.category == KeyCategory::kCharacter);
    EXPECT_EQ(a.codepoint, static_cast<uint32_t>(c.ch));
    EXPECT_EQ(a.keysym, static_cast<uint32_t>(c.ch));
    EXPECT_TRUE(a.feed_engine);
  }
}

// nihao 的 n/o 必须在有扫描码时仍是字母（端到端防回归）
TEST(InputKey, NihaoLettersSurviveScanCodes) {
  const char* word = "nihao";
  const UINT scans[] = {0x31, 0x17, 0x26, 0x18, 0x1E};  // n i h a o
  for (int i = 0; i < 5; ++i) {
    InputKey k;
    k.vkey = static_cast<uint32_t>(word[i]);
    k.scan_code = scans[i];
    const KeyAnalysis a = AnalyzeKey(k);
    EXPECT_TRUE(a.category == KeyCategory::kCharacter);
    EXPECT_EQ(a.codepoint, static_cast<uint32_t>(word[i]));
  }
}

// ---- 3. 0x20-0x2F 控制/导航键区不得被当作 ASCII 字符 --------------------
// 复现缺陷：DeriveCodepointAscii 曾用 vkey∈[0x20,0x7E] 判定，
//          导致 LEFT→'%'(0x25)、DOWN→'('(0x28)、
//          INSERT→'-'(0x2D)、DELETE→'.'(0x2E)。
// 影响：候选窗里按方向键会往拼音串里插入 '%'，上下页行为完全错乱。
TEST(InputKey, NavigationKeysProduceNoCodepoint) {
  const UINT nav[] = {VK_PRIOR, VK_NEXT,  VK_END,   VK_HOME, VK_LEFT,
                      VK_UP,    VK_RIGHT, VK_DOWN,  VK_SELECT, VK_PRINT,
                      VK_EXECUTE, VK_SNAPSHOT, VK_INSERT, VK_DELETE,
                      VK_HELP};
  for (UINT vk : nav) {
    InputKey k;
    k.vkey = vk;
    const KeyAnalysis a = AnalyzeKey(k);
    // 关键断言：codepoint 必须为 0，绝不能是ASCII 控制符
    EXPECT_EQ(a.codepoint, 0u);
  }
}

TEST(InputKey, ArrowKeysKeepKeysymAndNoChar) {
  struct Case { UINT vk; uint32_t sym; };
  const Case cases[] = {
      {VK_LEFT, 0xff51},   {VK_UP, 0xff52},  {VK_RIGHT, 0xff53},
      {VK_DOWN, 0xff54},   {VK_PRIOR, 0xff55},{VK_NEXT, 0xff56},
      {VK_HOME, 0xff50},   {VK_END, 0xff57},
  };
  for (const auto& c : cases) {
    InputKey k;
    k.vkey = c.vk;
    const KeyAnalysis a = AnalyzeKey(k);
    EXPECT_EQ(a.keysym, c.sym);
    EXPECT_EQ(a.codepoint, 0u);
  }
}

// INSERT/DELETE 不在 AnalyzeKey 的专门分支里，必须保证不产生字符
TEST(InputKey, InsertDeleteNotCharacters) {
  InputKey ins;
  ins.vkey = VK_INSERT;
  EXPECT_EQ(AnalyzeKey(ins).codepoint, 0u);
  InputKey del;
  del.vkey = VK_DELETE;
  EXPECT_EQ(AnalyzeKey(del).codepoint, 0u);
}

// ---- 4. 小键盘：keysym 必须是 XK_KP_*，不能是 ASCII 数字 ----------------
// 复现缺陷：旧代码对小键盘 0-9 返回 ASCII '0'-'9'（0x30-0x39）。
//          librime 收到 ASCII 数字会当作「选择第 N 个候选」，
//          导致用户在小键盘上按1 意外上屏了候选词。
// 真实值：XK_KP_0..XK_KP_9 = 0xffb0..0xffb9（keysymdef.h:232-241）
TEST(InputKey, NumpadDigitsUseX11KeypadKeysyms) {
  for (UINT v = VK_NUMPAD0; v <= VK_NUMPAD9; ++v) {
    InputKey k;
    k.vkey = v;
    k.scan_code = ::MapVirtualKeyA(v, MAPVK_VK_TO_VSC) & 0xFF;
    k.extended_key = true;
    const KeyAnalysis a = AnalyzeKey(k);
    EXPECT_TRUE(a.category == KeyCategory::kNumpad);
    EXPECT_EQ(a.keysym, 0xffb0u + (v - VK_NUMPAD0));
    EXPECT_FALSE(a.feed_engine);  // 绝不能被当成候选选择
  }
}

// ---- 5. 小键盘运算符 * 与 / 的扫描码不在 [0x47,0x53] --------------------
// 实测：小键盘 * = 0x37，/ = 0x35。旧代码区间判断会漏掉。
TEST(InputKey, NumpadOperatorsUsePreciseScanCodes) {
  InputKey mul;
  mul.vkey = VK_MULTIPLY;          // 0x6A == 'j'
  mul.scan_code = 0x37;
  mul.extended_key = true;
  const KeyAnalysis a = AnalyzeKey(mul);
  EXPECT_TRUE(a.category == KeyCategory::kNumpad);
  EXPECT_EQ(a.keysym, 0xffaau);// XK_KP_Multiply

  InputKey div;
  div.vkey = VK_DIVIDE;            // 0x6F == 'o'
  div.scan_code = 0x35;
  div.extended_key = true;
  const KeyAnalysis d = AnalyzeKey(div);
  EXPECT_TRUE(d.category == KeyCategory::kNumpad);
  EXPECT_EQ(d.keysym, 0xffafu);     // XK_KP_Divide
}

// ---- 6. 扩展位不能单独把小键盘字母区（a-i）判成小键盘 ------------------
// VK_NUMPAD1..9 == 0x61..0x69 == 'a'..'i'。若只看 extended_key，
// 主键盘上一个带扩展位的同值键会被误判。
TEST(InputKey, ExtendedBitAloneDoesNotStealLetters) {
  for (UINT v = VK_NUMPAD1; v <= VK_NUMPAD9; ++v) {
    InputKey k;
    k.vkey = v;
    k.extended_key = true;
    // 没有扫描码 → 仍按主键盘优先（字母）
    const KeyAnalysis a = AnalyzeKey(k);
    EXPECT_TRUE(a.category == KeyCategory::kCharacter);
    EXPECT_EQ(a.codepoint, v);
  }
}

// ---- 7. Alt / Super keysym 不得撞值 -------------------------------------
// 复现缺陷：旧常量 kAltL=0xffeb、kAltR=0xffec —— 那其实是
//          XK_Super_L / XK_Super_R。真实值见 keysymdef.h:324-327。
TEST(InputKey, AltAndSuperKeysymsDoNotCollide) {
  InputKey alt_l;
  alt_l.vkey = VK_LMENU;
  EXPECT_EQ(AnalyzeKey(alt_l).keysym, 0xffe9u);  // XK_Alt_L

  InputKey alt_r;
  alt_r.vkey = VK_RMENU;
  EXPECT_EQ(AnalyzeKey(alt_r).keysym, 0xffeau);  // XK_Alt_R

  InputKey win_l;
  win_l.vkey = VK_LWIN;
  EXPECT_EQ(AnalyzeKey(win_l).keysym, 0xffebu);  // XK_Super_L

  // Alt 与 Super 必须不同值
  EXPECT_NE(AnalyzeKey(alt_l).keysym, AnalyzeKey(win_l).keysym);
}

// 修饰键本身仍不喂引擎（回归防护）
TEST(InputKey, AltKeysStillNotFedToEngine) {
  for (UINT vk : {VK_MENU, VK_LMENU, VK_RMENU}) {
    InputKey k;
    k.vkey = vk;
    const KeyAnalysis a = AnalyzeKey(k);
    EXPECT_TRUE(a.category == KeyCategory::kModifier);
    EXPECT_FALSE(a.feed_engine);
  }
}

// ---- 8. 主键盘数字 vs 小键盘数字 ----------------------------------------
// 主键盘 1-9 选候选；小键盘 1-9 不选候选。
TEST(InputKey, MainboardDigitsSelectButNumpadDoesNot) {
  for (UINT v = '1'; v <= '9'; ++v) {
    InputKey k;
    k.vkey = v;
    k.scan_code = ::MapVirtualKeyA(v, MAPVK_VK_TO_VSC) & 0xFF;
    const KeyAnalysis a = AnalyzeKey(k);
    EXPECT_TRUE(a.category == KeyCategory::kSelectCandidate);
    EXPECT_EQ(a.select_display_index, v - '0');
  }
  for (UINT v = VK_NUMPAD1; v <= VK_NUMPAD9; ++v) {
    InputKey k;
    k.vkey = v;
    k.scan_code = ::MapVirtualKeyA(v, MAPVK_VK_TO_VSC) & 0xFF;
    const KeyAnalysis a = AnalyzeKey(k);
    EXPECT_TRUE(a.category == KeyCategory::kNumpad);
    EXPECT_EQ(a.select_display_index, 0u);
  }
}

// ---- 9. F 键与字母在**无扫描码**时仍按主键盘优先（G3-A1 既有约定）------
TEST(InputKey, AmbiguousRangeDefaultsToMainKeyboard) {
  // 无扫描码、无扩展位 → 0x60-0x7E 一律按字母。
  // ⚠️ 断言必须逐键执行，否则循环体一次都不进 → 0 断言会被判失败。
  uint32_t checked = 0;
  for (UINT v = 0x60; v <= 0x7E; ++v) {
    InputKey k;
    k.vkey = v;
    const KeyAnalysis a = AnalyzeKey(k);
    // 该区间不应出现小键盘/功能键分类
    EXPECT_FALSE(a.category == KeyCategory::kFunction);
    EXPECT_FALSE(a.category == KeyCategory::kNumpad);
    ++checked;
  }
  EXPECT_EQ(checked, 0x7Eu - 0x60u + 1u);  // 确认循环真的跑完了 31 次
}

// ---- 10. 已解析字符 vs 物理按键事件的区分（任务书 §1 明确要求）----------
// 宿主已经拿到字符（例如 TSF 转换后）时，字符是权威的，
// 不能因为 VK 恰好落在歧义区就被改写成小键盘。
TEST(InputKey, ResolvedCharBeatsAmbiguousVKey) {
  InputKey k;
  k.primary_char = U'中';   // 宿主已解析
  k.vkey = 0;               // 无物理键
  const KeyAnalysis a = AnalyzeKey(k);
  EXPECT_EQ(a.codepoint, static_cast<uint32_t>(U'中'));
  EXPECT_TRUE(a.category == KeyCategory::kCharacter);

  // 已解析字符 + 歧义 VK → 仍以字符为准
  InputKey k2;
  k2.primary_char = U'你';
  k2.vkey = VK_NUMPAD7;     // 0x67 == 'g'
  k2.scan_code = 0x47;      // 但这是小键盘7 的扫描码
  const KeyAnalysis a2 = AnalyzeKey(k2);
  EXPECT_EQ(a2.codepoint, static_cast<uint32_t>(U'你'));
}

// KeySymMap 兼容层必须与新入口一致（防止两处漂移）
TEST(KeySymMapCompat, MatchesUnifiedEntry) {
  EXPECT_EQ(Win32ToX11KeySym(VK_BACK), 0xff08u);
  EXPECT_EQ(Win32ToX11KeySym(VK_ESCAPE), 0xff1bu);
  EXPECT_EQ(Win32ToX11KeySym(VK_RETURN), 0xff0du);
  EXPECT_EQ(Win32ToX11KeySym(static_cast<uint32_t>('a')),
            static_cast<uint32_t>('a'));
  // 'n' 不能变成小键盘键（G3-A1 回归防护）
  EXPECT_EQ(Win32ToX11KeySym(static_cast<uint32_t>('n')),
            static_cast<uint32_t>('n'));
}

// ===========================================================================
// 二、CandidateListViewModel（UI 假数据单测）
// ===========================================================================

TEST(ViewModel, EmptySnapshotIsIdle) {
  EngineSnapshot s;
  CandidateListViewModel m;
  m.UpdateFromSnapshot(s);
  EXPECT_TRUE(m.state() == SessionState::kIdle);
  EXPECT_FALSE(m.visible());
  EXPECT_TRUE(m.empty());
}

TEST(ViewModel, CompositionWithCandidatesIsVisible) {
  CandidateListViewModel m;
  m.UpdateFromSnapshot(MakeSnapshot({L"你好", L"拟好", L"泥壕"}, 0, 3));
  EXPECT_TRUE(m.state() == SessionState::kComposing);
  EXPECT_TRUE(m.visible());
  EXPECT_EQ(m.size(), static_cast<size_t>(3));
  EXPECT_EQ(m.composition(), std::wstring(L"ni hao"));
}

TEST(ViewModel, DeepCopiesStrings) {
  CandidateListViewModel m;
  {
    EngineSnapshot s;
    s.composition = L"ni hao";
    s.page_size = 1;
    s.total_count = 1;
    CandidateViewItem it;
    it.text = L"你好";
    it.display_index = 1;
    s.candidates.push_back(it);
    m.UpdateFromSnapshot(s);
  }  // snapshot 销毁
  // ViewModel 必须仍持有有效字符串
  EXPECT_EQ(m.At(0)->text, std::wstring(L"你好"));
}

TEST(ViewModel, IndexSemanticsAreDistinct) {
  CandidateListViewModel m;
  // 第二页：page=1, page_size=3 → 全局起始 3
  m.UpdateFromSnapshot(MakeSnapshot({L"A", L"B", L"C"}, 1, 3, 9));
  const CandidateViewItem* first = m.At(0);
  EXPECT_TRUE(first != nullptr);
  if (first == nullptr) return;
  EXPECT_EQ(first->page_index, 0u);       // 页内位置 0
  EXPECT_EQ(first->display_index, 1u);    // 展示序号 1
  EXPECT_EQ(first->global_index, 3u);     // 全局索引 3（= 1*3 + 0）

  // 按三种索引查到的应是同一条
  EXPECT_TRUE(m.ByDisplayIndex(1) == first);
  EXPECT_TRUE(m.ByGlobalIndex(3) == first);
  EXPECT_TRUE(m.At(0) == first);
}

TEST(ViewModel, DisplayIndexZeroMeansNotSelectable) {
  CandidateListViewModel m;
  EngineSnapshot s;
  s.composition = L"x";
  s.page_size = 1;
  s.total_count = 1;
  CandidateViewItem it;
  it.text = L"词";
  it.display_index = 0;       // 不展示
  it.display_assigned = true;  // 显式声明「无序号」
  s.candidates.push_back(it);
  m.UpdateFromSnapshot(s);
  EXPECT_TRUE(m.ByDisplayIndex(1) == nullptr);
  EXPECT_EQ(m.size(), static_cast<size_t>(1));
}

TEST(ViewModel, DisplayIndexAutoAssignedWhenMissing) {
  CandidateListViewModel m;
  EngineSnapshot s;
  s.composition = L"x";
  s.page_size = 2;
  s.total_count = 2;
  CandidateViewItem a;
  a.text = L"甲";
  a.display_index = 0;  // 宿主没给
  CandidateViewItem b;
  b.text = L"乙";
  b.display_index = 0;
  s.candidates.push_back(a);
  s.candidates.push_back(b);
  m.UpdateFromSnapshot(s);
  // ViewModel 应补上 1-based 序号，否则数字键选词失效
  EXPECT_EQ(m.At(0)->display_index, 1u);
  EXPECT_EQ(m.At(1)->display_index, 2u);
}

TEST(ViewModel, PagingState) {
  CandidateListViewModel m;
  std::vector<std::wstring> texts;
  for (int i = 0; i < 10; ++i) texts.push_back(L"词");
  m.UpdateFromSnapshot(MakeSnapshot(texts, 0, 3));

  EXPECT_EQ(m.page_count(), 4u);   // 10/3 向上取整
  EXPECT_FALSE(m.has_prev_page());
  EXPECT_TRUE(m.has_next_page());
  EXPECT_EQ(m.PageIndicator(), std::wstring(L"1/4"));

  // 第 2 页：总数仍是 10（引擎给的是全局总数，不是当前页条数）
  m.UpdateFromSnapshot(MakeSnapshot({L"a", L"b", L"c"}, 1, 3, 10));
  EXPECT_TRUE(m.has_prev_page());
  EXPECT_TRUE(m.has_next_page());
  EXPECT_EQ(m.PageIndicator(), std::wstring(L"2/4"));

  // 最后一页（全局 10 条 → 第 4 页只有 1 条）
  m.UpdateFromSnapshot(MakeSnapshot({L"x"}, 3, 3, 10));
  EXPECT_TRUE(m.has_prev_page());
  EXPECT_FALSE(m.has_next_page());
  EXPECT_EQ(m.PageIndicator(), std::wstring(L"4/4"));
}

TEST(ViewModel, HighlightMovement) {
  CandidateListViewModel m;
  m.UpdateFromSnapshot(MakeSnapshot({L"a", L"b", L"c"}, 0, 3));
  EXPECT_EQ(m.highlighted_page_index(), 0u);

  EXPECT_TRUE(m.MoveHighlight(1));
  EXPECT_EQ(m.highlighted_page_index(), 1u);
  EXPECT_TRUE(m.MoveHighlight(1));
  EXPECT_EQ(m.highlighted_page_index(), 2u);
  // 到底了
  EXPECT_FALSE(m.MoveHighlight(1));
  EXPECT_EQ(m.highlighted_page_index(), 2u);
  // 到顶了
  EXPECT_FALSE(m.MoveHighlight(-3));
}

TEST(ViewModel, HighlightCycleWraps) {
  CandidateListViewModel m;
  m.UpdateFromSnapshot(MakeSnapshot({L"a", L"b", L"c"}, 0, 3));
  m.CycleHighlight(-1);  // 从 0 往前绕 → 2
  EXPECT_EQ(m.highlighted_page_index(), 2u);
  m.CycleHighlight(1);   // → 0
  EXPECT_EQ(m.highlighted_page_index(), 0u);
}

TEST(ViewModel, HighlightClampedWhenListShrinks) {
  CandidateListViewModel m;
  m.UpdateFromSnapshot(MakeSnapshot({L"a", L"b", L"c", L"d"}, 0, 4));
  m.SetHighlighted(3);
  EXPECT_EQ(m.highlighted_page_index(), 3u);
  // 列表缩到 1 条 → 高亮必须被夹回 0，不能越界
  m.UpdateFromSnapshot(MakeSnapshot({L"z"}, 0, 1));
  EXPECT_EQ(m.highlighted_page_index(), 0u);
  EXPECT_TRUE(m.Highlighted() != nullptr);
}

TEST(ViewModel, CommitTextLifecycle) {
  CandidateListViewModel m;
  EngineSnapshot s;
  s.has_commit = true;
  s.commit_text = L"你好";
  m.UpdateFromSnapshot(s);
  EXPECT_TRUE(m.has_pending_commit());
  EXPECT_EQ(m.pending_commit(), std::wstring(L"你好"));
  m.ConsumeCommit();
  EXPECT_FALSE(m.has_pending_commit());
  EXPECT_TRUE(m.pending_commit().empty());
}

TEST(ViewModel, ClearResetsEverything) {
  CandidateListViewModel m;
  m.UpdateFromSnapshot(MakeSnapshot({L"a", L"b"}, 0, 2));
  m.SetHighlighted(1);
  m.Clear();
  EXPECT_TRUE(m.state() == SessionState::kIdle);
  EXPECT_FALSE(m.visible());
  EXPECT_TRUE(m.empty());
  EXPECT_EQ(m.highlighted_page_index(), 0u);
  EXPECT_EQ(m.page_count(), 0u);
  EXPECT_TRUE(m.composition().empty());
}

TEST(ViewModel, ClearThenQueryIsSafe) {
  CandidateListViewModel m;
  m.Clear();
  // 清空后所有查询都必须安全返回，不崩溃
  EXPECT_TRUE(m.At(0) == nullptr);
  EXPECT_TRUE(m.Highlighted() == nullptr);
  EXPECT_TRUE(m.ByDisplayIndex(1) == nullptr);
  EXPECT_TRUE(m.ByGlobalIndex(0) == nullptr);
  EXPECT_FALSE(m.MoveHighlight(1));
  EXPECT_FALSE(m.CycleHighlight(1));
  EXPECT_FALSE(m.SetHighlighted(5));
  EXPECT_TRUE(m.PageIndicator().empty());
  EXPECT_TRUE(m.HighlightedDisplayLabel().empty());
}

TEST(ViewModel, ZeroCandidatesHidesWindow) {
  CandidateListViewModel m;
  EngineSnapshot s;
  s.composition = L"xyz";  // 有组合串但没候选
  s.page_size = 0;
  s.total_count = 0;
  m.UpdateFromSnapshot(s);
  EXPECT_FALSE(m.visible());
}

TEST(ViewModel, UnicodeSurrogatePairHandled) {
  CandidateListViewModel m;
  EngineSnapshot s;
  s.composition = L"ni";
  s.page_size = 1;
  s.total_count = 1;
  CandidateViewItem it;
  it.text = L"😀";  // U+1F600，非 BMP，需代理对
  it.display_index = 1;
  s.candidates.push_back(it);
  m.UpdateFromSnapshot(s);
  // 必须是 2 个 wchar_t 且完好
  EXPECT_EQ(m.At(0)->text.size(), static_cast<size_t>(2));
  EXPECT_EQ(static_cast<uint32_t>(m.At(0)->text[0]), 0xD83Du);
  EXPECT_EQ(static_cast<uint32_t>(m.At(0)->text[1]), 0xDE00u);
}

TEST(ViewModel, DebugSummaryOmitsCandidateText) {
  CandidateListViewModel m;
  m.UpdateFromSnapshot(MakeSnapshot({L"秘密词条"}, 0, 1));
  const std::string s = m.DebugSummary();
  EXPECT_TRUE(s.find("秘密") == std::string::npos);
  EXPECT_TRUE(s.find("items=1") != std::string::npos);
}

TEST(ViewModel, HighlightedDisplayLabel) {
  CandidateListViewModel m;
  m.UpdateFromSnapshot(MakeSnapshot({L"甲", L"乙", L"丙"}, 0, 3));
  EXPECT_EQ(m.HighlightedDisplayLabel(), std::wstring(L"1"));
  m.SetHighlighted(2);
  EXPECT_EQ(m.HighlightedDisplayLabel(), std::wstring(L"3"));
}

// ===========================================================================
// 覆盖矩阵（说明各层职责，避免误以为这里测了真实引擎）
// ===========================================================================
//
// 本文件（focus_tests.exe，纯逻辑，用**假数据**）：
//   · input/InputKey 的全部转换规则
//   · CandidateListViewModel 的索引/分页/高亮/提交/清空
//   · KeySymMap 兼容层与统一入口的一致性
//
// focus_rime_tests.exe（真实 librime，独立进程）：
//   · 真实候选生成、Commit、分页、退格、Esc、编码、生命周期
//
// focus_ime_demo.exe（真实 librime + 真实窗口）：
//   · 候选窗实际显示、键盘/鼠标选词、翻页、焦点切换、截图
//
// 三者缺一不可：逻辑对不代表引擎对，引擎对不代表窗口对。
