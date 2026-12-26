// tsf/FocusKeyMap.h — 按键意图分类（吃键判据的单一事实源）
//
// 一次按键「该不该吃、吃了算什么」全部定义在此，便于统一调整与单元测试。
// 注意分工：VK → keysym / 字符 的转换在 src/input/InputKey（另一层唯一入口），
// 本文件只产出 KeyIntent。修改此文件等于修改产品行为，需同步更新
// docs/TEST_PLAN.md 的用例。
//
// 隐私说明：本文件只处理**虚拟键码**（整数），不接触字符内容。
// 引擎收到的也是键码，由 librime 自行判断是字母还是控制键。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_TSF_FOCUS_KEY_MAP_H_
#define FOCUS_TSF_FOCUS_KEY_MAP_H_

#include <cstdint>

#include "input/InputKey.h"

namespace focus {

bool IsDirectNumericKey(const InputKey& key, bool composing);

// 按键语义分类。
enum class KeyIntent : int {
  kNone = 0,        // 不处理，交给宿主
  kAppendPinyin,    // 追加到组合串（A-Z）
  kBackspace,       // 删除
  kCommit,          // 上屏（空格）
  kEnter,           // 确认上屏
  kSelectCandidate, // 数字键 1-9
  kPageDown,        // 下一候选页
  kPageUp,          // 上一候选页
  kToggleChinese,   // 中英文切换
  kCancel,          // 取消组合
};

// 修饰键掩码 kModNone/kModShift/kModCtrl/kModAlt
// 定义在 input/InputKey.h（**唯一事实源**），本文件 include 它即可用。
// G3-A2 要求「建立唯一的键码转换入口，消除相互矛盾的重复实现」：
//   此前 FocusKeyMap 与 KeySymMap 各定义一套键码规则，且对
//   「字母 vs 小键盘」的处理相反，导致 G3-A1 的 nihao→iha 缺陷。

// 判定一次按键的意图。
//   vkey : TSF ITfKeyEventSink 回调传入的 wParam（**已转换**的键码）
//   mods : kMod* 掩码
//
// ⚠️ Win32 键码固有的重叠（实测自 SDK 10.0.26100.0\um\winuser.h）：
//      VK_NUMPAD1..9  = 0x61..0x69，与小写 a..i 完全相同
//      VK_F1..VK_F11  = 0x70..0x7A，与小写 p..z 完全相同
//      VK_MULTIPLY    = 0x6A ('j')、VK_ADD = 0x6B ('k')、VK_SUBTRACT = 0x6D ('m')
//    因此**无法**在 0x61..0x7A 区间内区分字母与小键盘/功能键。
//    这是 Win32 键码设计本身的问题，不是本实现的缺陷。
//    本函数按「TSF 已转换、主键盘优先」处理该区间，即 0x61..0x7A 视为字母；
//    小键盘选候选走数字行 1-9（0x31..0x39），不依赖 VK_NUMPAD*。
//    将来若需支持小键盘选候选，须改用 ITfKeystrokeMgr 的原始 scan code 区分。
KeyIntent ClassifyKey(uint32_t vkey, uint32_t mods);
KeyIntent ClassifyKey(const InputKey& key);

// 「引擎在当前组合状态下会不会真的消费这个键」。
//
// ⚠️ 这个函数决定 TSF 的 OnTestKeyDown / OnKeyDown 是否吃键，两处**必须**
//    用同一答案。回答错了的后果不是「行为不理想」，而是键被静默吞掉：
//    TSF 在测试阶段返回 TRUE 的键不会再交给应用。
//
//    依据：librime 的 Editor 只在 ctx->IsComposing() 时才走 keymap
//    （gear/editor.cc:51），空组合时 Backspace/空格/数字/Esc 全部是 kNoop。
//    实测症状：空组合按退格删不掉字（2026-10-26 用户反馈）。
bool EngineHandlesIntent(KeyIntent intent, bool composing);

// 该意图对应的候选展示序号（仅 kSelectCandidate 有意义）。
// 返回 0 表示不是候选选择键。
unsigned int CandidateDisplayIndex(uint32_t vkey);

// 是否为「字母」键（用于组合串追加判断）。
bool IsLetterKey(uint32_t vkey);

}  // namespace focus

#endif  // FOCUS_TSF_FOCUS_KEY_MAP_H_
