// src/engine/KeySymMap.cpp — 兼容层实现（已废弃，逻辑委托 InputKey）
//
// 详见头文件说明。唯一的事实在 src/input/InputKey.cpp。

#include "engine/KeySymMap.h"

#include <windows.h>

namespace focus {

uint32_t Win32ToX11KeySym(uint32_t vkey) {
  // ⚠️ 用显式构造而非 FromSystemState：
  //    FromSystemState 会读GetKeyState，在单元测试进程里不确定。
  //    这里只需要「无扫描码、无扩展位、无修饰键」这一确定输入。
  InputKey key;
  key.vkey = vkey;
  const KeyAnalysis a = AnalyzeKey(key);
  if (a.keysym != 0) return a.keysym;
  // 未识别的键原样透传（ASCII 区天然等于 keysym）。
  return vkey;
}

bool HasDedicatedKeySym(uint32_t vkey) {
  InputKey key;
  key.vkey = vkey;
  const KeyAnalysis a = AnalyzeKey(key);
  switch (a.category) {
    case KeyCategory::kCharacter:
    case KeyCategory::kSelectCandidate:
      // 字符类没有「专门」的 keysym，它就是字符本身。
      return false;
    default:
      return a.keysym != 0;
  }
}

}  // namespace focus