// tsf/FocusKeyMap.cpp
//
// ⚠️ VK 常量一律使用 windows.h 定义，**不得硬编码数值**。
//    教训：VK_OEM_1 是 0xBA（虚拟键码），不是 ASCII ';'（0x3B）。
//    TSF 的 wParam 给的是虚拟键码，硬编码 ASCII 会导致中英文切换失效。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include "tsf/FocusKeyMap.h"

#include <windows.h>

#include "input/InputKey.h"

namespace focus {

bool IsDirectNumericKey(const InputKey& key, bool composing) {
  if (composing || (key.mods & (kModCtrl | kModAlt))) return false;
  const auto analysis = AnalyzeKey(key);
  return (analysis.codepoint >= '0' && analysis.codepoint <= '9') ||
      (analysis.category == KeyCategory::kNumpad &&
       key.vkey >= VK_NUMPAD0 && key.vkey <= VK_NUMPAD9);
}

bool IsLetterKey(uint32_t vkey) {
  return (vkey >= 'A' && vkey <= 'Z') || (vkey >= 'a' && vkey <= 'z');
}

unsigned int CandidateDisplayIndex(uint32_t vkey) {
  // 数字行 1-9 → 候选 1-9
  if (vkey >= '1' && vkey <= '9') return vkey - '0';
  // 小键盘 1-9（VK_NUMPAD1..9 = 0x61..0x69，与小写字母重叠，
  // 但 TSF 回调中主键盘字母也是该区间，无法区分 —— 见头文件说明）。
  // 因此本函数**不**把该区间当作候选选择键，避免抢走字母输入。
  return 0;
}

KeyIntent ClassifyKey(uint32_t vkey, uint32_t mods) {
  InputKey key;
  key.vkey = vkey;
  key.mods = mods;
  return ClassifyKey(key);
}

KeyIntent ClassifyKey(const InputKey& key) {
  // ⚠️ 唯一事实源是 input/InputKey.cpp（任务书 G3-A2 §1）。
  //    本函数只做「KeyCategory → KeyIntent」的语义映射，
  //    **不再自己判断键码**，避免与引擎侧出现两套矛盾规则。
  //    G3-A1 的根因正是两处各判各的（FocusKeyMap 说「主键盘优先」，
  //    KeySymMap 却按 VK 语义把小键盘映射掉了）。
  const KeyAnalysis a = AnalyzeKey(key);
  const uint32_t vkey = key.vkey;
  const uint32_t mods = key.mods;

  // 带 Alt/Ctrl 的组合键一律交给宿主（系统快捷键优先级高于输入法），
  // **但有例外**：Esc 即使带 Ctrl 也要被输入法吃掉（取消输入），
  // 否则用户 Ctrl+Esc 想取消时会被系统菜单截走。
  const bool ctrl_shortcut =
      (mods & kModCtrl) && a.category != KeyCategory::kToggle &&
      a.category != KeyCategory::kCancel;
  if ((mods & kModAlt) || ctrl_shortcut) {
    return KeyIntent::kNone;
  }

  switch (a.category) {
    case KeyCategory::kToggle:
      return KeyIntent::kToggleChinese;
    case KeyCategory::kCancel:
      return KeyIntent::kCancel;
    case KeyCategory::kBackspace:
      return KeyIntent::kBackspace;
    case KeyCategory::kCommit:
      // 空格与回车都归kCommit；KeyIntent 保留 kEnter 供 UI 区分
      return (vkey == VK_RETURN) ? KeyIntent::kEnter : KeyIntent::kCommit;
    case KeyCategory::kSelectCandidate:
      return KeyIntent::kSelectCandidate;
    case KeyCategory::kPageDown:
      return KeyIntent::kPageDown;
    case KeyCategory::kPageUp:
      return KeyIntent::kPageUp;
    case KeyCategory::kCharacter:
      // 字母进拼音组合串；标点交给 librime 的 punctuator
      // （中文模式出全角「；」「，」，英文模式原样输出）。
      // 两者都必须由输入法消费，否则中文模式下打出来的仍是英文标点。
      // 数字已在上面归为 kSelectCandidate，不在此列。
      return (IsLetterKey(vkey) || a.codepoint != 0) ? KeyIntent::kAppendPinyin
                                                    : KeyIntent::kNone;
    default:
      return KeyIntent::kNone;
  }
}

bool EngineHandlesIntent(KeyIntent intent, bool composing) {
  switch (intent) {
    case KeyIntent::kToggleChinese:
      // 中英切换不经过引擎，任何时候都自己处理。
      return true;
    case KeyIntent::kAppendPinyin:
      // 字母/标点必然开一个新组合（speller / punctuator）——
      // 空组合时也要吃，否则中文模式下打不出第一个字母。
      return true;
    case KeyIntent::kBackspace:
    case KeyIntent::kCommit:
    case KeyIntent::kEnter:
    case KeyIntent::kSelectCandidate:
    case KeyIntent::kPageUp:
    case KeyIntent::kPageDown:
    case KeyIntent::kCancel:
      // 只在有组合时才有意义。空组合时放行给应用，
      // 否则「删不了字 / 空格打不出空格 / 数字打不出数字 / Esc 关不掉对话框」。
      return composing;
    default:
      return false;
  }
}

}  // namespace focus
