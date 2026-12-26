// src/engine/KeySymMap.h — （已废弃，仅保留兼容层）
//
// ⚠️ **本文件不再是键码转换的事实源。**
//
// G3-A2 审查发现：工程里有两张互相矛盾的键码表——
// 本文件按「Win32 VK 语义」映射，src/tsf/FocusKeyMap 按「主键盘优先」
// 处理同一区间，两处对0x6E('n')/0x70('p') 的处理**相反**。
// 后果是 nihao 的首尾键被当成小键盘运算键丢弃（G3-A1 根因）。
//
// 现在统一由 src/input/InputKey.{h,cpp} 处理：
//   · 输入事件模型（字符 / 功能键 / 扫描码 / 修饰键）
//   · 唯一的 VK → X11 keysym 转换
//   · 是否喂给引擎的判定
//
// 本文件仅做两件事：
//   1. 保留原函数名，转调InputKey（让既有调用点不必立刻大改）
//   2. 保留 keysym:: 常量（测试与其他代码引用它们）
//
// 新代码请直接用input/InputKey.h。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_ENGINE_KEYSYM_MAP_H_
#define FOCUS_ENGINE_KEYSYM_MAP_H_

#include <cstdint>

#include "input/InputKey.h"

namespace focus {

// librime 使用的 X11 keysym 常量（与 include/X11/keysymdef.h 一致）。
// 保留供测试与日志引用；实际转换请走 InputKey。
namespace keysym {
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
constexpr uint32_t kF1 = 0xffbe;  // F1-F12 连续
constexpr uint32_t kKP_Enter = 0xff8d;
constexpr uint32_t kKP_Multiply = 0xffaa;
constexpr uint32_t kKP_Add = 0xffab;
constexpr uint32_t kKP_Separator = 0xffac;
constexpr uint32_t kKP_Subtract = 0xffad;
constexpr uint32_t kKP_Decimal = 0xffae;
constexpr uint32_t kKP_Divide = 0xffaf;
constexpr uint32_t kShiftL = 0xffe1;
constexpr uint32_t kShiftR = 0xffe2;
constexpr uint32_t kControlL = 0xffe3;
constexpr uint32_t kControlR = 0xffe4;
constexpr uint32_t kAltL = 0xffeb;
constexpr uint32_t kAltR = 0xffec;
constexpr uint32_t kSuperL = 0xffeb;
constexpr uint32_t kCapsLock = 0xffe5;
constexpr uint32_t kPause = 0xff13;
constexpr uint32_t kScrollLock = 0xff14;
constexpr uint32_t kNumLock = 0xff7f;
}  // namespace keysym

// ---------------------------------------------------------------------------
// 兼容层（已废弃）
// ---------------------------------------------------------------------------

// Win32 虚拟键码 → X11 keysym。
//
// ⚠️ 语义已变：现在会经由 InputKey 的完整判定（含扫描码/扩展位），
//    不再单纯按「Win32 VK 语义」猜小键盘/F 键。
//    无扫描码时按主键盘优先。
//
//    新代码请用 InputKey + AnalyzeKey。
uint32_t Win32ToX11KeySym(uint32_t vkey);

// 是否有「无歧义的」对应 keysym。
bool HasDedicatedKeySym(uint32_t vkey);

}  // namespace focus

#endif  // FOCUS_ENGINE_KEYSYM_MAP_H_