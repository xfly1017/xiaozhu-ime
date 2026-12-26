// src/input/InputKey.h — 统一的输入事件模型与键码转换（**唯一事实源**）
//
// 为什么必须重��这一层
// --------------------
// G3-A2 审查发现工程里有**两张互相矛盾的键码表**：
//   1. src/tsf/FocusKeyMap.{h,cpp}  按「KeyIntent」分类，含 VK_OEM_* 判断
//   2. src/engine/KeySymMap.{h,cpp} 按「VK → X11 keysym」转换
// 两处各自定义了 0x08/0x1B/0x0D/0x25 等值，且对「字母 vs 小键盘」的
// 处理给出了**相反**的决定：
//   - FocusKeyMap.h 记录了「无法区分，主键盘优先」
//   - KeySymMap.cpp 却按「Win32 VK 语义」把小键盘/F 键映射掉了
// 结果：'n'(0x6E) 被当成 kKP_Decimal，nihao 只剩 iha（G3-A1 的根因）。
//
// 本文件确立唯一入口：
//   宿主（TSF / Demo / 未来任何前端）→ 构造 InputKey → 交给引擎
// 所有转换（字符推导、keysym 生成、意图判定）都在这里，且互不矛盾。
//
// 三类输入必须区分（任务书 §1）
// -----------------------------
//   1. **字符输入**（primary_char非空）：字母、标点、中文
//      来源可能是键盘物理按键，也可能是 IME 已转换的字符（TSF 场景）。
//      必须靠 primary_char 传递字符本身，不能指望 VK 能反推出字符。
//   2. **功能键**（功能键集合）：Backspace/Escape/Enter/方向键/F 键
//      它们没有字符，只能靠 VK + keysym 传递。
//   3. **扫描码与修饰键**：extended_key / mods
//      VK 在 0x60-0x7F 区间与字母重叠时，**只有扫描码**能区分
//      主键盘与小键盘/功能键。这是 Win32 的固有限制，
//      任何映射表都绕不开，只能显式建模。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_INPUT_INPUT_KEY_H_
#define FOCUS_INPUT_INPUT_KEY_H_

#include <cstdint>

namespace focus {

// ---------------------------------------------------------------------------
// 修饰键（与 Windows / librime 各自一致的值语义，此处只做统一）
// ---------------------------------------------------------------------------
enum InputModifiers : uint32_t {
  kModNone = 0,
  kModShift = 1u << 0,
  kModCtrl = 1u << 1,
  kModAlt = 1u << 2,
  kModWin = 1u << 3,
  kModCapsOn = 1u << 4,
};

// ---------------------------------------------------------------------------
// 输入事件：一次按键的完整描述
// ---------------------------------------------------------------------------
struct InputKey {
  // Win32 虚拟键码（VK_*）。宿主拿到的原始值。
  uint32_t vkey = 0;

  // **物理**扫描码（MakeCode 的低位），来自 TSF 的 lParam 或
  // Windows 消息的 lParam。用于区分主键盘/小键盘。
  // 0 表示宿主未提供（此时退化为「只看 VK」的行为，见下）。
  uint32_t scan_code = 0;

  // 修饰键（InputModifiers 掩码）。
  uint32_t mods = kModNone;

  // 该键产生的**字符**（UTF-32 码位），0 表示无字符。
  //
  // 关键设计：宿主若已知字符（例如 TSF 已经过 TranslateMessage，
  // 或未来接入 ITfKeyEventSink 的 wParam 转换结果），直接填这里，
  // 引擎**不再**从 VK 反推字符。这样才可能支持中文直接输入、
  // 以及VK 无法表达的一切情况。
  //
  // 0 时由引擎用 Win32ToChar() + 当前键盘状态推导。
  uint32_t primary_char = 0;

  // 该键来自**扩展区**（小键盘、右 Ctrl/Alt、Insert/Delete/Home/End...）。
  // Windows 消息的 lParam bit 24。用于二次校验。
  bool extended_key = false;

  // 从当前系统键盘状态读取修饰键（宿主未提供 mods 时的后备方案）。
  // 在单元测试里不可用（无消息循环），故设计成显式调用。
  static InputKey FromSystemState(uint32_t vkey, uint32_t scan_code = 0,
                                  bool extended = false);

  // 显式构造（宿主已知字符时使用）。字符用 UTF-32 码位。
  static InputKey FromChar(uint32_t codepoint, uint32_t vkey = 0,
                           uint32_t mods = kModNone);

  // 判定辅助
  bool shift() const { return (mods & kModShift) != 0; }
  bool ctrl() const { return (mods & kModCtrl) != 0; }
  bool alt() const { return (mods & kModAlt) != 0; }

  // 是否有可用字符（primary_char 或可从 VK+键盘状态推导）
  bool HasCharacter() const { return primary_char != 0; }
};

// ---------------------------------------------------------------------------
// 唯一的转换入口
// ---------------------------------------------------------------------------

// 输入类别。用于日志与调试，以及前端决定是否显示候选窗。
enum class KeyCategory : int {
  kUnknown = 0,
  kCharacter,      // 字母/数字/标点，会进入组合串
  kSelectCandidate, // 数字 1-9（ASCII 主键盘）
  kCommit,         // 空格 / 回车
  kBackspace,
  kCancel,         // Esc
  kPageUp,
  kPageDown,
  kArrowLeft,
  kArrowRight,
  kFunction,       // F1-F12
  kNumpad,         // 小键盘（extended 区）
  kModifier,       // Shift/Ctrl/Alt/Win 本身
  kToggle,         // 中英文切换（Shift 空格等）
};

// 分类结果。
struct KeyAnalysis {
  KeyCategory category = KeyCategory::kUnknown;

  // 若 category == kSelectCandidate，这是展示序号（1-based）；否则 0。
  uint32_t select_display_index = 0;

  // X11 keysym（librime 用的值）。
  uint32_t keysym = 0;

  // 送进 librime 的 mask（librime 的 K_* 位定义，与 Win32 的不同）。
  uint32_t rime_mask = 0;

  // 解析出的字符（UTF-32），0 表示无字符。
  uint32_t codepoint = 0;

  // 是否应把该键交给引擎处理。
  // 明确属于宿主快捷键的返回 false（前端不该吃掉）。
  bool feed_engine = false;
};

// 唯一入口：给定 InputKey，产出分类 + keysym + librime mask。
//
// ⚠️ 该函数**不**读取系统键盘状态（除FromSystemState 显式调用外），
//    因此在无消息循环的单元测试里结果完全确定。
KeyAnalysis AnalyzeKey(const InputKey& key);

// librime 的 mask 位（src/rime/key_event.cc）：
//   kShiftMask = 1<<0, kLockMask = 1<<1, kCtrlMask = 1<<2,
//   kAltMask = 1<<3, kReleaseMask = 1<<4
uint32_t ToRimeMask(uint32_t mods);

}  // namespace focus

#endif  // FOCUS_INPUT_INPUT_KEY_H_