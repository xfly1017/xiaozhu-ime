// src/input/InputKey.cpp — 唯一键码转换入口的实现

#include "input/InputKey.h"

#include <windows.h>

namespace focus {
namespace {

// ---------------------------------------------------------------------------
// X11 keysym 常量（librime include/X11/keysymdef.h）
// 只列实际用到的，避免整个头文件进来。
// ---------------------------------------------------------------------------
namespace sym {
constexpr uint32_t kBackSpace = 0xff08;
constexpr uint32_t kTab = 0xff09;
constexpr uint32_t kReturn = 0xff0d;
constexpr uint32_t kEscape = 0xff1b;
constexpr uint32_t kDelete = 0xffff;
constexpr uint32_t kHome = 0xff50;
constexpr uint32_t kLeft = 0xff51;
constexpr uint32_t kUp = 0xff52;
constexpr uint32_t kRight = 0xff53;
constexpr uint32_t kDown = 0xff54;
constexpr uint32_t kPageUp = 0xff55;
constexpr uint32_t kPageDown = 0xff56;
constexpr uint32_t kEnd = 0xff57;
constexpr uint32_t kKP_Enter = 0xff8d;
constexpr uint32_t kShiftL = 0xffe1;
constexpr uint32_t kShiftR = 0xffe2;
constexpr uint32_t kControlL = 0xffe3;
constexpr uint32_t kControlR = 0xffe4;
constexpr uint32_t kCapsLock = 0xffe5;
// ⚠️ Alt 与 Super 曾经写成 0xffeb/0xffec —— 那是 Super_L/Super_R！
//    真实值（third_party/librime/include/X11/keysymdef.h:324-327，已用
//    keyaudit 探针核对）：
//      XK_Alt_L   = 0xffe9
//      XK_Alt_R   = 0xffea
//      XK_Super_L = 0xffeb
//      XK_Super_R = 0xffec
//    写错的后果：Alt 被上报成 Win/Super 键，librime 的 shift/alt 状态机
//    与前端快捷键判定（Alt+X 复制粘贴）都会拿到错误的修饰键语义。
constexpr uint32_t kAltL = 0xffe9;
constexpr uint32_t kAltR = 0xffea;
constexpr uint32_t kSuperL = 0xffeb;
constexpr uint32_t kSuperR = 0xffec;
constexpr uint32_t kF1_base = 0xffbe;  // F1-F12 连续（XK_F12 = 0xffc9）
constexpr uint32_t kPause = 0xff13;
}  // namespace sym

// ---------------------------------------------------------------------------
// 扫描码区间（**实测自 MapVirtualKeyA(VK, MAPVK_VK_TO_VSC)**，见 tools/keyaudit）
//
//⚠️ 关键事实（G3-A2-H 审查新发现，旧版写错过）：
//   · F1-F10 扫描码 0x3B..0x44，但 **F11=0x57、F12=0x58，不在这个区间内**。
//     旧代码只判 [0x3B,0x44] → F11/F12 落回「字符分支」，
//     VK_F11(0x7A) 被当成字母 'z'、VK_F12(0x7B) 被当成 '{'。
//   · 小键盘运算符 * 与 / 的扫描码是 **0x37 / 0x35**，也不在 [0x47,0x53]。
//     旧代码同样漏判（靠 extended_key 侥幸兜住，但逻辑上不成立）。
//   · 小键盘 0-9 与 + - . 的扫描码确实是 0x47..0x53。
//
// 因此改为**枚举精确扫描码集合**，而不是区间猜测。
// ---------------------------------------------------------------------------
bool IsFunctionKeyScanCode(uint32_t sc) {
  // F1-F12: 0x3B..0x44 (F1-F10) + 0x57,0x58 (F11,F12)
  if (sc >= 0x3B && sc <= 0x44) return true;
  return sc == 0x57 || sc == 0x58;
}

bool IsNumpadScanCode(uint32_t sc) {
  // 小键盘 0-9 与 + - . : 0x47..0x53
  if (sc >= 0x47 && sc <= 0x53) return true;
  // 小键盘运算符 * = 0x37, / = 0x35
  if (sc == 0x37 || sc == 0x35) return true;
  // 小键盘 Enter = 0x1C（与主键盘 Enter 同扫描码，靠扩展位区分）
  return sc == 0x1C;
}

// ---------------------------------------------------------------------------
// 控制/导航键区：0x20-0x2F
//
// ⚠️ 这里 VK 值**恰好落在 ASCII 可见字符区**（0x20..0x2F），
//    但它们根本不是字符：
//      0x20 SPACE 0x21 PRIOR 0x22 NEXT  0x23 END   0x24 HOME
//      0x25 LEFT  0x26 UP    0x27 RIGHT 0x28 DOWN  0x29 SELECT
//      0x2A PRINT 0x2B EXECUTE 0x2C SNAPSHOT 0x2D INSERT 0x2E DELETE
//      0x2F HELP
//    旧代码 DeriveCodepointAscii() 用 `vkey>=0x20 && vkey<=0x7E` 判定，
//    会把 LEFT 推成 '%'(0x25)、DOWN 推成 '('(0x28)、
//    INSERT 推成 '-'(0x2D)、DELETE 推成 '.'(0x2E) —— 全部错误。
//    这些键必须在字符推导**之前**就被排除。
// ---------------------------------------------------------------------------
bool IsControlNavigationVk(uint32_t vkey) {
  return vkey >= VK_SPACE && vkey <= VK_HELP;
}

// ---------------------------------------------------------------------------
// 无歧义的 VK → keysym 映射
//
// ⚠️ 这里**故意不含** F1-F12 与小键盘运算/数字键。
//    原因（实测自 SDK 10.0.26100.0\um\winuser.h）：
//      VK_NUMPAD1..9 = 0x61..0x69，与小写 a..i 完全同值
//      VK_F1..F11= 0x70..0x7A，与小写 p..z 完全同值
//      VK_MULTIPLY  = 0x6A ('j')、VK_ADD = 0x6B ('k')
//    在没有扫描码的情况下，这些键**无法**与字母区分。
//    G3-A1 的根因正是把'n'(0x6E) 映射成 kKP_Decimal，
//    导致 nihao 只剩 iha。
//
//    本文件的做法：
//      · scan_code == 0（宿主未提供）→ 该区间一律视为字母（主键盘优先）
//      · extended_key == true 或 scan_code 非主键盘 → 视为小键盘/F 键
//    这样「区分不了」这件事被显式建模，而不是靠猜。
// ---------------------------------------------------------------------------
uint32_t VkToUnambiguousKeySym(uint32_t vkey) {
  switch (vkey) {
    // 控制键区：与 ASCII 无重叠，可无条件映射
    case VK_BACK:   return sym::kBackSpace;
    case VK_TAB:    return sym::kTab;
    case VK_RETURN: return sym::kReturn;
    case VK_ESCAPE: return sym::kEscape;
    case VK_DELETE: return sym::kDelete;

    // 导航键区：0x21-0x28，与 ASCII 无重叠
    case VK_PRIOR:  return sym::kPageUp;
    case VK_NEXT:   return sym::kPageDown;
    case VK_END:    return sym::kEnd;
    case VK_HOME:   return sym::kHome;
    case VK_LEFT:   return sym::kLeft;
    case VK_UP:     return sym::kUp;
    case VK_RIGHT:  return sym::kRight;
    case VK_DOWN:   return sym::kDown;

    // 修饰键
    case VK_SHIFT:  return sym::kShiftL;
    case VK_CONTROL:return sym::kControlL;
    case VK_MENU:   return sym::kAltL;
    case VK_CAPITAL:return sym::kCapsLock;
    case VK_PAUSE:  return sym::kPause;
    default: break;
  }

  // 左右分开的修饰键
  if (vkey == VK_LSHIFT) return sym::kShiftL;
  if (vkey == VK_RSHIFT) return sym::kShiftR;
  if (vkey == VK_LCONTROL) return sym::kControlL;
  if (vkey == VK_RCONTROL) return sym::kControlR;
  if (vkey == VK_LMENU) return sym::kAltL;
  if (vkey == VK_RMENU) return sym::kAltR;
  if (vkey == VK_LWIN) return sym::kSuperL;

  return 0;  // 无专门映射
}

// 是否为「疑似小键盘/功能键」的歧义区间。
// 仅在 extended_key 或扫描码可判定时才按小键盘处理。
bool IsAmbiguousRange(uint32_t vkey) {
  return (vkey >= VK_NUMPAD0 && vkey <= VK_DIVIDE) ||
         (vkey >= VK_F1 && vkey <= VK_F12);
}

// 小键盘/F 键 → keysym（只在确认为小键盘/功能键时调用）
uint32_t AmbiguousToKeySym(uint32_t vkey) {
  if (vkey >= VK_F1 && vkey <= VK_F12) {
    return sym::kF1_base + (vkey - VK_F1);
  }
  if (vkey >= VK_NUMPAD0 && vkey <= VK_NUMPAD9) {
    // ⚠️ 小键盘数字**不能**用 ASCII 数字 keysym（0x30-0x39）。
    //    X11 有专用的 XK_KP_0..XK_KP_9（0xffb0..0xffb9，
    //    见keysymdef.h:232-241）。用 ASCII 会让 librime 把小键盘 1
    //    当成「选择第 1 个候选」—— 这正是 demo 里刻意拦下kNumpad 的原因，
    //    但引擎侧必须给出正确的 keysym，不能依赖前端拦截。
    return 0xffb0u + (vkey - VK_NUMPAD0);
  }
  switch (vkey) {
    case VK_MULTIPLY: return 0xffaa;  // XK_KP_Multiply
    case VK_ADD:      return 0xffab;  // XK_KP_Add
    case VK_SEPARATOR:return 0xffac;  // XK_KP_Separator
    case VK_SUBTRACT: return 0xffad;  // XK_KP_Subtract
    case VK_DECIMAL:  return 0xffae;  // XK_KP_Decimal
    case VK_DIVIDE:   return 0xffaf;  // XK_KP_Divide
    // ⚠️ Win32 没有 VK_NUMPADENTER 常量（SDK 里查无此名）。
    //    小键盘回车与主键盘回车都是 VK_RETURN(0x0D)，
    //    只能靠扩展位区分（extended_key）。这里返回 0 表示「走回车分支」。
    default: return 0;
  }
}

bool IsModifierVk(uint32_t vkey) {
  switch (vkey) {
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT:
    case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:
    case VK_MENU: case VK_LMENU: case VK_RMENU:
    case VK_LWIN: case VK_RWIN:
    case VK_CAPITAL: case VK_NUMLOCK: case VK_SCROLL:
      return true;
    default:
      return false;
  }
}

// 从 VK 推导字符（**仅限 ASCII 主键区**，不查系统状态）。
//
// ⚠️ 为什么不调 ToUnicodeEx：
//    1) 它依赖 GetKeyboardLayout() 与键盘状态，在**单元测试进程**
//       （无消息循环、无真实键盘事件）里结果不确定，
//       会让 ClassifyKey / AnalyzeKey 无法做确定性单测 ——
//       G3-A2 重构时这正是回归的原因。
//    2) 输入法的字母/数字输入本来就只关心 ASCII 主键区；
//       非 US 布局的字母变音、IME 已转换字符应由宿主通过
//       InputKey::primary_char 显式传入，而不是在这里猜。
//
// 因此本函数只做一件确定的事：
//   VK 落在 0x20-0x7E（ASCII 可见字符区）→ 该字符
//   Shift + 字母 → 转大写（拼音输入法不关心大小写，但保持正确）
//   其它一律返回 0（交给功能键/未知分支）。
uint32_t DeriveCodepointAscii(uint32_t vkey, uint32_t mods) {
  if (vkey < 0x20 || vkey > 0x7E) return 0;

  // ⚠️ 0x20-0x2F 是控制/导航键区，VK 值恰好落在 ASCII 区但**不是字符**。
  //    见 IsControlNavigationVk() 的说明。必须在下面的大小写换算**之前**排除，
  //    否则 LEFT 会被推成 '%'、INSERT 会被推成 '-'、DELETE 会被推成 '.'。
  if (IsControlNavigationVk(vkey)) return 0;

  // OEM 区（0xBA 起的 VK_OEM_*）不是 ASCII，跳过。
  if (vkey >= 0xBA) return 0;

  uint32_t cp = vkey;
  const bool upper = (mods & kModShift) != 0;
  const bool caps = (mods & kModCapsOn) != 0;
  // CapsLock 取反Shift（标准Windows 行为）
  const bool make_upper = (upper != caps);

  // 主键盘数字 + Shift → 上档符号（! @ # $ % ^ & * ( )）。
  //
  // ⚠️ 为什么必须在这里处理：不处理的话 cp 仍是 '1'，会被下面
  //    AnalyzeKey 的「1-9 = 选候选」分支吃掉 —— 表现为中文模式下
  //    Shift+1/Shift+2 变成"选第 1/2 个候选"，@ ! # 一个都打不出来。
  //
  // ⚠️ 这里是 **US 布局**的上档映射。AZERTY 等布局的数字行上档不同，
  //    但中文用户的键盘环境绝大多数是 US 布局；而本项目刻意不调
  //    ToUnicodeEx（原因见上方注释：会让单测不确定）。
  //    将来若要支持其他布局，正确做法是宿主通过 primary_char 传入。
  if (upper && vkey >= '0' && vkey <= '9') {
    static const uint32_t kShiftedDigits[] = {')', '!', '@', '#', '$',
                                              '%', '^', '&', '*', '('};
    return kShiftedDigits[vkey - '0'];
  }

  // Windows VK_A..VK_Z 始终为大写键码；先归一化，再应用修饰键。
  if (cp >= U'A' && cp <= U'Z') {
    cp = cp - U'A' + U'a';
  }
  if (make_upper && cp >= U'a' && cp <= U'z') {
    cp = cp - U'a' + U'A';
  }
  return cp;
}

// OEM 标点键 → X11 keysym（同时等价于 ASCII 码位）。
//
// 为什么单独一张表：VK_OEM_* 全部 >= 0xBA，不在 DeriveCodepointAscii 的
// 处理范围内；而 Shift 会改变同一个物理键的字符（, ↔ <）。
// 这里只覆盖 US 布局的标准标点键；非 US 布局的差异由宿主通过
// primary_char 显式传入（TSF 场景下可由 ToUnicodeEx 取得）。
//
// 注意：`-` 与 `=` 不在此表内 —— 它们保留为候选翻页键。
uint32_t OemPunctuationKeySym(uint32_t vkey, bool shift) {
  switch (vkey) {
    case VK_OEM_1:      return shift ? 0x3a : 0x3b;  // : ;
    case VK_OEM_2:      return shift ? 0x3f : 0x2f;  // ? /
    case VK_OEM_3:      return shift ? 0x7e : 0x60;  // ~ `
    case VK_OEM_4:      return shift ? 0x7b : 0x5b;  // { [
    case VK_OEM_5:      return shift ? 0x7c : 0x5c;  // | backslash
    case VK_OEM_6:      return shift ? 0x7d : 0x5d;  // } ]
    case VK_OEM_7:      return shift ? 0x22 : 0x27;  // " '
    case VK_OEM_COMMA:  return shift ? 0x3c : 0x2c;  // < ,
    case VK_OEM_PERIOD: return shift ? 0x3e : 0x2e;  // > .
    // `-` `=` 曾经是翻页键，已归还给字符（2026-10-26，对齐微信输入法）。
    // 翻页改由 schema 的 key_binder 在 `has_menu` 时接管。
    case VK_OEM_MINUS:  return shift ? 0x5f : 0x2d;  // _ -
    case VK_OEM_PLUS:   return shift ? 0x2b : 0x3d;  // + =
    default:            return 0;
  }
}

}  // namespace

uint32_t ToRimeMask(uint32_t mods) {
  // librime src/rime/key_event.cc 的位定义：
  //   kShiftMask = 1<<0, kLockMask = 1<<1, kCtrlMask = 1<<2,
  //   kAltMask = 1<<3, kReleaseMask = 1<<4
  uint32_t m = 0;
  if (mods & kModShift) m |= 1u << 0;
  if (mods & kModCapsOn) m |= 1u << 1;
  if (mods & kModCtrl)  m |= 1u << 2;
  if (mods & kModAlt)   m |= 1u << 3;
  return m;
}

InputKey InputKey::FromSystemState(uint32_t vkey, uint32_t scan_code,
                                   bool extended) {
  InputKey k;
  k.vkey = vkey;
  k.scan_code = scan_code;
  k.extended_key = extended;
  if (::GetKeyState(VK_SHIFT) & 0x8000) k.mods |= kModShift;
  if (::GetKeyState(VK_CONTROL) & 0x8000) k.mods |= kModCtrl;
  if (::GetKeyState(VK_MENU) & 0x8000) k.mods |= kModAlt;
  if (::GetKeyState(VK_CAPITAL) & 0x0001) k.mods |= kModCapsOn;
  // 注意：不填 primary_char，交给 AnalyzeKey 推导，
  // 保证「宿主提供字符」与「引擎推导字符」两条路径行为一致。
  return k;
}

InputKey InputKey::FromChar(uint32_t codepoint, uint32_t vkey, uint32_t mods) {
  InputKey k;
  k.primary_char = codepoint;
  k.vkey = vkey;
  k.mods = mods;
  return k;
}

KeyAnalysis AnalyzeKey(const InputKey& key) {
  KeyAnalysis out;
  out.rime_mask = ToRimeMask(key.mods);

  // ---- 0. 修饰键本身不喂给引擎 --------------------------------------
  // librime 自己跟踪 Shift/Ctrl 状态，前端重复喂会导致 mask 叠加。
  if (IsModifierVk(key.vkey)) {
    out.category = KeyCategory::kModifier;
    out.feed_engine = false;
    out.keysym = VkToUnambiguousKeySym(key.vkey);
    return out;
  }

  // ---- 1. 解析字符 ---------------------------------------------------
  // 优先用宿主给的字符；没有则按 ASCII 主键区推导（确定、可单测）。
  uint32_t cp = key.primary_char;
  if (cp == 0) {
    cp = DeriveCodepointAscii(key.vkey, key.mods);
  }
  out.codepoint = cp;

  // ---- 2. 功能键（有专门 keysym，不看字符）----------------------------
  switch (key.vkey) {
    case VK_BACK:
      out.category = KeyCategory::kBackspace;
      out.keysym = sym::kBackSpace;
      out.feed_engine = true;
      return out;
    case VK_ESCAPE:
      out.category = KeyCategory::kCancel;
      out.keysym = sym::kEscape;
      out.feed_engine = true;
      return out;
    case VK_LEFT:
      out.category = KeyCategory::kArrowLeft;
      out.keysym = sym::kLeft;
      out.feed_engine = true;
      return out;
    case VK_RIGHT:
      out.category = KeyCategory::kArrowRight;
      out.keysym = sym::kRight;
      out.feed_engine = true;
      return out;
    case VK_PRIOR:
      out.category = KeyCategory::kPageUp;
      out.keysym = sym::kPageUp;
      out.feed_engine = true;
      return out;
    case VK_NEXT:
      out.category = KeyCategory::kPageDown;
      out.keysym = sym::kPageDown;
      out.feed_engine = true;
      return out;
    case VK_UP:
      out.keysym = sym::kUp;
      out.feed_engine = true;
      break;  // 仍需判断是不是翻页（Windows 输入法习惯用上下键翻候选）
    case VK_DOWN:
      out.keysym = sym::kDown;
      out.feed_engine = true;
      break;
    default:
      break;
  }

  // ---- 3. 小键盘 / F 键（歧义区，仅在可判定时）------------------------
  //
  // ⚠️ 判定顺序很关键（任务书 §1「不得仅以有无扫描码区分主键盘与功能键」）：
  //
  //  1. **先看扫描码归属**，再看扩展位。
  //     实测（keyaudit）：主键盘字母 'n'/'o'/'p' 的 VK 虽然等于
  //     VK_DECIMAL/VK_DIVIDE/VK_F1，但它们自己的扫描码是 0x31/0x18/0x19，
  //     落在主键盘字母区，既不是 F 键区也不是小键盘区 → 必须判为字母。
  //
  //  2. **扩展位不能单独当作小键盘证据**。
  //     右 Ctrl/右 Alt、导航键、Insert/Delete 等也都带扩展位；
  //     旧代码 `key.extended_key || 扫描码在区间` 会把
  //     「主键盘上带扩展位的键」误判成小键盘。
  //     现在只有当扫描码**也**指向小键盘/F 区，或扫描码缺失但 VK
  //     在歧义区且带扩展位（宿主确实只给了扩展位）时才判小键盘。
  //
  //  3. 扫描码区间用**精确集合**而非区间猜测：
  //     F11=0x57 / F12=0x58 不在 [0x3B,0x44]；
  //     小键盘 * = 0x37、/ = 0x35 不在 [0x47,0x53]。
  if (IsAmbiguousRange(key.vkey)) {
    // ⚠️ 宿主**已经解析出字符**时，字符是权威的（任务书 §1
    //「明确区分已经解析的文本字符和物理按键事件」）。
    //    此时 VK 只是附带的物理信息，不得用它把字符改写成小键盘/F 键。
    //    例：宿主给出 primary_char=U'你'、vkey=VK_NUMPAD7(0x67)，
    //    若继续按扫描码判小键盘，'你' 就会被丢掉。
    if (key.primary_char == 0) {
      const bool sc_is_func = IsFunctionKeyScanCode(key.scan_code);
      const bool sc_is_numpad = IsNumpadScanCode(key.scan_code);
      const bool has_sc = key.scan_code != 0;

      bool is_numpad = false;
      bool is_func = false;
      if (has_sc) {
        // 扫描码是权威证据：主键盘字母的扫描码（0x1E..0x32）不会命中上面任一集合，
        // 因此这里可以直接用扫描码裁决，无需再猜。
        is_func = sc_is_func;
        is_numpad = sc_is_numpad;
      } else if (key.extended_key) {
        // 宿主没给扫描码，只给了扩展位 —— 仅当 VK 落在**运算符区**
        // （0x6A-0x6F，这些键在主键盘上另有 VK_OEM_* 表示）
        // 时才判小键盘；0x60-0x69（与 a-i 同值）保持主键盘优先。
        is_numpad = (key.vkey >= VK_MULTIPLY && key.vkey <= VK_DIVIDE);
        is_func = (key.vkey >= VK_F1 && key.vkey <= VK_F12);
      }

      if (is_func || is_numpad) {
        const bool is_fkey = (key.vkey >= VK_F1 && key.vkey <= VK_F12);
        out.category =
            is_fkey ? KeyCategory::kFunction : KeyCategory::kNumpad;
        out.keysym = AmbiguousToKeySym(key.vkey);
        // F 键不该喂给引擎（会打断组合串）；小键盘数字同样不该
        // 被当成候选选择键。feed_engine=false 让宿主只做导航/忽略。
        out.feed_engine = false;
        out.codepoint = 0;
        return out;
      }
      // 不可判定 → 落到下面的字符分支（主键盘优先）
    }
  }

  // ---- 3b. OEM 键（; ' , . / - = 等）：一律按标点输入 -----------------
  // ⚠️ VK_OEM_* 是**虚拟键码**，不是ASCII。US 布局下：
  //    VK_OEM_1 = ';'/':'、VK_OEM_4 = '['/'{'、VK_OEM_7 = '''/'"'
  //  这些键在不同布局下产出的字符不同，故不能靠 VK 直接推出 ASCII，
  //  只能按「Windows 输入法习惯的物理键位」定义行为。
  //
  // ⚠️ `-` 和 `=` 2026-10-26 起**不再是**翻页键（用户决定对齐微信输入法）：
  //    微信/搜狗的行为是「候选窗出现时翻页，否则输出原字符」。这个条件判断
  //    属于引擎层（schema 的 key_binder `when: has_menu`），不该在按键分类里
  //    硬编码成 kPageDown —— 否则没候选时永远打不出 `-`。
  //    真正的翻页键还有 PageUp/PageDown（见上面 VK_PRIOR/VK_NEXT）。

  // ⚠️ 分号/单引号**不再**是「中英切换键」。
  //    中英切换改为单按 Shift（微软拼音/搜狗习惯）。若继续占用，
  //    这两个最常用的标点会被永久吞掉 —— 用户实际上打不出 `；` 和 `'`。
  //    其余 OEM 标点一并交给 librime 的 punctuator：
  //    中文模式出全角「；」「，」「“”」，英文模式原样输出。
  const uint32_t oem_keysym = OemPunctuationKeySym(key.vkey, key.shift());
  if (oem_keysym != 0) {
    out.category = KeyCategory::kCharacter;
    out.keysym = oem_keysym;
    out.codepoint = oem_keysym;
    out.feed_engine = true;
    return out;
  }

  // ---- 4. 空格 / 回车：上屏 ------------------------------------------
  // Ctrl+空格是中英切换（Windows 通用习惯），优先于上屏。
  if (key.vkey == VK_SPACE && (key.mods & kModCtrl)) {
    out.category = KeyCategory::kToggle;
    out.keysym = 0x20;
    out.feed_engine = false;
    return out;
  }
  if (key.vkey == VK_SPACE) {
    // Shift+空格用于切换模式，不上屏。
    if (key.shift()) {
      out.category = KeyCategory::kToggle;
      out.feed_engine = false;
      out.keysym = 0x20;
      return out;
    }
    out.category = KeyCategory::kCommit;
    out.keysym = 0x20;  // XK_space
    out.feed_engine = true;
    return out;
  }
  if (key.vkey == VK_RETURN) {
    out.category = KeyCategory::kCommit;
    out.keysym = sym::kReturn;
    out.feed_engine = true;
    return out;
  }

  // ---- 5. 数字 1-9：选候选 -------------------------------------------
  // 只认ASCII 数字（有字符），不看小键盘 —— 小键盘数字与字母同值，
  // 在歧义区未判定时无法安全区分。
  if (cp >= U'1' && cp <= U'9') {
    out.category = KeyCategory::kSelectCandidate;
    out.select_display_index = cp - U'0';
    out.keysym = cp;  // X11 里 ASCII 数字与 keysym 同值
    out.feed_engine = true;
    return out;
  }

  // ---- 6. 有字符 → 字符输入 ------------------------------------------
  if (cp != 0) {
    out.category = KeyCategory::kCharacter;
    out.keysym = cp;  // ASCII 区字符与 keysym 同值；非 BMP 会被 librime 忽略
    out.feed_engine = true;
    return out;
  }

  // ---- 7. 兜底：无字符、无专门 keysym --------------------------------
  const uint32_t dedicated = VkToUnambiguousKeySym(key.vkey);
  if (dedicated != 0) {
    out.category = KeyCategory::kFunction;
    out.keysym = dedicated;
    out.feed_engine = true;
    return out;
  }

  out.category = KeyCategory::kUnknown;
  out.keysym = 0;
  out.feed_engine = false;
  return out;
}

}  // namespace focus
