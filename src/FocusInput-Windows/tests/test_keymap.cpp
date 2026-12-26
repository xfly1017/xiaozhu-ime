// tests/test_keymap.cpp — 按键映射测试
//
// 覆盖任务书 §6.2 的全部按键行为。行为变更必须同步改本测试与 TEST_PLAN.md。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include "tests/test_framework.h"

#include <windows.h>

#include "tsf/FocusKeyMap.h"

using namespace focus;

TEST(KeyMap, LetterKeysAppendPinyin) {
  EXPECT_EQ(ClassifyKey('A', kModNone), KeyIntent::kAppendPinyin);
  EXPECT_EQ(ClassifyKey('Z', kModNone), KeyIntent::kAppendPinyin);
  EXPECT_EQ(ClassifyKey('a', kModNone), KeyIntent::kAppendPinyin);
  EXPECT_TRUE(IsLetterKey('n'));
  EXPECT_TRUE(IsLetterKey('I'));
  EXPECT_FALSE(IsLetterKey('1'));
  // Shift 会把 a 归一化为 A，两者都应视为字母
  EXPECT_EQ(ClassifyKey('A', kModShift), KeyIntent::kAppendPinyin);
}

TEST(KeyMap, BackspaceAndEnter) {
  EXPECT_EQ(ClassifyKey(VK_BACK, kModNone), KeyIntent::kBackspace);
  EXPECT_EQ(ClassifyKey(VK_RETURN, kModNone), KeyIntent::kEnter);
  EXPECT_EQ(ClassifyKey(VK_SPACE, kModNone), KeyIntent::kCommit);
  EXPECT_EQ(ClassifyKey(VK_ESCAPE, kModNone), KeyIntent::kCancel);
  EXPECT_EQ(ClassifyKey(VK_ESCAPE, kModCtrl), KeyIntent::kCancel);
}

TEST(KeyMap, CtrlSpaceTogglesChinese) {
  // Windows 通用习惯：Ctrl+Space 切中英文
  EXPECT_EQ(ClassifyKey(VK_SPACE, kModCtrl), KeyIntent::kToggleChinese);
  // 普通空格仍是上屏
  EXPECT_EQ(ClassifyKey(VK_SPACE, kModNone), KeyIntent::kCommit);
}

TEST(KeyMap, SemicolonAndQuoteArePunctuationNotToggle) {
  // ⚠️ 契约变更（G4-a）：中英切换改为「单按 Shift」，
  //    分号/单引号必须是可输入的标点。
  //    旧实现把它们当成切换键，结果是「键被吃掉、什么也不发生」——
  //    用户既切不了中英，也打不出 `；` 和 `'`。
  EXPECT_EQ(ClassifyKey(VK_OEM_1, kModNone), KeyIntent::kAppendPinyin);
  EXPECT_EQ(ClassifyKey(VK_OEM_4, kModNone), KeyIntent::kAppendPinyin);

  // 反向断言：绝不能又被当成切换键吞掉。
  EXPECT_TRUE(ClassifyKey(VK_OEM_1, kModNone) != KeyIntent::kToggleChinese);
  EXPECT_TRUE(ClassifyKey(VK_OEM_4, kModNone) != KeyIntent::kToggleChinese);

  // 逗号句号同样必须交给引擎（中文模式应出「，」「。」）。
  EXPECT_EQ(ClassifyKey(VK_OEM_COMMA, kModNone), KeyIntent::kAppendPinyin);
  EXPECT_EQ(ClassifyKey(VK_OEM_PERIOD, kModNone), KeyIntent::kAppendPinyin);
}

TEST(KeyMap, CandidateSelectionByNumber) {
  for (int i = 1; i <= 9; ++i) {
    const unsigned int idx = CandidateDisplayIndex('0' + i);
    EXPECT_EQ(idx, static_cast<unsigned int>(i));
    EXPECT_EQ(ClassifyKey('0' + i, kModNone), KeyIntent::kSelectCandidate);
  }
  EXPECT_EQ(CandidateDisplayIndex('0'), 0u);
  // 小键盘键码与小写字母重叠，无法区分，故不作为候选选择键
  EXPECT_EQ(CandidateDisplayIndex(VK_NUMPAD1), 0u);
}

TEST(KeyMap, PagingKeys) {
  // 真正的翻页键是 PageUp / PageDown（VK_PRIOR / VK_NEXT）。
  EXPECT_EQ(ClassifyKey(VK_NEXT, kModNone), KeyIntent::kPageDown);
  EXPECT_EQ(ClassifyKey(VK_PRIOR, kModNone), KeyIntent::kPageUp);
}

TEST(KeyMap, MinusAndEqualAreCharactersNotPaging) {
  // 2026-10-26 对齐微信输入法：`-` `=` 不再硬编码为翻页键。
  // 「候选窗出现时翻页」由 schema 的 key_binder（when: has_menu）决定，
  // 所以在按键分类这一层它们必须是普通字符，否则没候选时永远打不出 `-`。
  EXPECT_EQ(ClassifyKey(VK_OEM_MINUS, kModNone), KeyIntent::kAppendPinyin);
  EXPECT_EQ(ClassifyKey(VK_OEM_PLUS, kModNone), KeyIntent::kAppendPinyin);
  EXPECT_EQ(ClassifyKey(VK_OEM_MINUS, kModShift), KeyIntent::kAppendPinyin);
  EXPECT_EQ(ClassifyKey(VK_OEM_PLUS, kModShift), KeyIntent::kAppendPinyin);
}

TEST(KeyMap, ModifierPassthrough) {
  // 带 Alt 或 Ctrl 的组合键不应被输入法抢走（否则无法复制粘贴等）
  EXPECT_EQ(ClassifyKey('C', kModCtrl), KeyIntent::kNone);
  EXPECT_EQ(ClassifyKey('V', kModCtrl), KeyIntent::kNone);
  EXPECT_EQ(ClassifyKey('A', kModAlt), KeyIntent::kNone);
  EXPECT_EQ(ClassifyKey('A', kModCtrl | kModShift), KeyIntent::kNone);
}

TEST(KeyMap, NonInputKeysIgnored) {
  // 注意：VK_F5 == 0x74 == 't'，Win32 键码与小写字母固有重叠，
  // 该区间按「TSF 已转换、主键盘优先」处理为字母。详见 FocusKeyMap.h 说明。
  // 因此这里只能用**不落在** a-z 0x61..0x7A 区间的键做反例。
  EXPECT_EQ(ClassifyKey(VK_LEFT, kModNone), KeyIntent::kNone);
  EXPECT_EQ(ClassifyKey(VK_UP, kModNone), KeyIntent::kNone);
  EXPECT_EQ(VK_F5, static_cast<unsigned>('t'));  // 记录该事实，防回归误改
}
// ---------------------------------------------------------------------------
// 2026-10-26 回归：TSF 吃键判据必须与引擎实际行为一致
//
// 事故：OnTestKeyDown 只看「有会话 && 中文模式」就返回 TRUE，
// 而空组合时 librime 对 Backspace/空格/数字/Esc 全返回 kNoop，
// 于是这些键在测试阶段被吃掉、处理阶段又没人管 → 静默失效。
// 用户表现：「删除键有一定概率无效」（有拼音串时正常，没有时删不掉字）。
// ---------------------------------------------------------------------------
TEST(KeyMap, EngineHandlesIntentMatchesLibrimeEditor) {
  // 空组合：只有字母/标点会开新组合，其余一律不该被吃。
  EXPECT_FALSE(EngineHandlesIntent(KeyIntent::kBackspace, false));
  EXPECT_FALSE(EngineHandlesIntent(KeyIntent::kCommit, false));      // 空格
  EXPECT_FALSE(EngineHandlesIntent(KeyIntent::kEnter, false));
  EXPECT_FALSE(EngineHandlesIntent(KeyIntent::kSelectCandidate, false));  // 数字
  EXPECT_FALSE(EngineHandlesIntent(KeyIntent::kCancel, false));      // Esc
  EXPECT_FALSE(EngineHandlesIntent(KeyIntent::kPageUp, false));
  EXPECT_FALSE(EngineHandlesIntent(KeyIntent::kPageDown, false));
  EXPECT_FALSE(EngineHandlesIntent(KeyIntent::kNone, false));

  // 空组合下仍必须吃：字母/标点开局、中英切换。
  EXPECT_TRUE(EngineHandlesIntent(KeyIntent::kAppendPinyin, false));
  EXPECT_TRUE(EngineHandlesIntent(KeyIntent::kToggleChinese, false));

  // 组合态：这些键都归输入法。
  EXPECT_TRUE(EngineHandlesIntent(KeyIntent::kBackspace, true));
  EXPECT_TRUE(EngineHandlesIntent(KeyIntent::kCommit, true));
  EXPECT_TRUE(EngineHandlesIntent(KeyIntent::kEnter, true));
  EXPECT_TRUE(EngineHandlesIntent(KeyIntent::kSelectCandidate, true));
  EXPECT_TRUE(EngineHandlesIntent(KeyIntent::kCancel, true));
  EXPECT_TRUE(EngineHandlesIntent(KeyIntent::kPageUp, true));
  EXPECT_TRUE(EngineHandlesIntent(KeyIntent::kPageDown, true));
  EXPECT_TRUE(EngineHandlesIntent(KeyIntent::kAppendPinyin, true));

  // kNone 永远不吃（否则 Ctrl+C / 方向键会被吞）。
  EXPECT_FALSE(EngineHandlesIntent(KeyIntent::kNone, true));
}
