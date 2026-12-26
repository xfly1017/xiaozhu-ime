// tsf/FocusMenu.cpp
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include "tsf/FocusMenu.h"

#include "tsf/FocusProbe.h"

namespace focus {
namespace {

constexpr wchar_t kOwnerClass[] = L"FocusMenuOwner";

// 本 DLL 的模块句柄。不能用 GetModuleHandle(nullptr) —— 那拿到的是**宿主进程**
// 的 EXE，窗口类会挂到别人的实例上。用「本文件里某个函数地址」反查最可靠。
HINSTANCE SelfModule() {
  HMODULE module = nullptr;
  ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&SelfModule), &module);
  return reinterpret_cast<HINSTANCE>(module);
}

LRESULT CALLBACK OwnerWndProc(HWND hwnd, UINT msg, WPARAM wparam,
                              LPARAM lparam) {
  return ::DefWindowProcW(hwnd, msg, wparam, lparam);
}

// 菜单需要「属于本线程的一个窗口」来当 owner：TrackPopupMenu 用它决定
// 焦点归属、点外收起、以及 WM_COMMAND 的投递目标。
// 窗口不可见、0 尺寸，纯属载体。
HWND CreateOwnerWindow() {
  static bool registered = false;
  if (!registered) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &OwnerWndProc;
    wc.hInstance = SelfModule();
    wc.lpszClassName = kOwnerClass;
    ::RegisterClassExW(&wc);  // 已存在会返回 0，但类可用，无需处理
    registered = true;
  }
  return ::CreateWindowExW(WS_EX_TOOLWINDOW, kOwnerClass, L"", WS_POPUP, 0, 0,
                           0, 0, nullptr, nullptr, SelfModule(), nullptr);
}

void AppendItem(HMENU menu, UINT id, const wchar_t* text, bool enabled = true) {
  ::AppendMenuW(menu, MF_STRING | (enabled ? MF_ENABLED : MF_GRAYED), id, text);
}

}  // namespace

unsigned ShowFocusContextMenu(POINT screen_point) {
  HWND owner = CreateOwnerWindow();
  if (owner == nullptr) {
    ProbeLog("menu-no-owner", 0, true);
    return 0;
  }

  HMENU menu = ::CreatePopupMenu();
  if (menu == nullptr) {
    ::DestroyWindow(owner);
    return 0;
  }

  // 与微信输入法同一套条目。当前只有「设置」「关于」接了真实动作，
  // 另外两项是占位（用户明确要求先只弹层，不实现功能）。
  AppendItem(menu, kMenuCustomizeToolbar, L"自定义工具栏(&T)");
  ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendItem(menu, kMenuSettings, L"设置(&S)");
  AppendItem(menu, kMenuQuickTransfer, L"文件快传(&F)");
  AppendItem(menu, kMenuAbout, L"关于(&A)");
  AppendItem(menu, kMenuHelp, L"帮助与反馈(&H)");

  // ---- 定位 -----------------------------------------------------------------
  // TSF 传进来的 pt 实测不可靠：2026-10-26 10:25 那次日志显示
  //   langbar-right-click → (1.7 秒后) menu-command 0
  // 也就是说菜单**确实创建并阻塞了**，但弹在用户看不到的地方，于是被点掉取消。
  // 触发路径永远是鼠标点击，光标必然停在条目上 —— 用光标位置最稳，
  // TSF 的 pt 只在光标坐标拿不到时才作为兜底。
  POINT anchor = screen_point;
  POINT cursor = {};
  if (::GetCursorPos(&cursor) &&
      ::MonitorFromPoint(cursor, MONITOR_DEFAULTTONULL) != nullptr) {
    anchor = cursor;
  }
  // 两个都记：TSF 原值用来确认根因，实际锚点用来复现「看见的」位置。
  ProbeLog("menu-pt-x", static_cast<unsigned>(screen_point.x), false);
  ProbeLog("menu-pt-y", static_cast<unsigned>(screen_point.y), false);
  ProbeLog("menu-anchor-x", static_cast<unsigned>(anchor.x), false);
  ProbeLog("menu-anchor-y", static_cast<unsigned>(anchor.y), false);

  // ---- 前置 + 弹出 -----------------------------------------------------------
  // 不前置自己的话，点菜单外部不会收起（Win32 老规矩）。
  // TSF 的回调线程通常不是前台线程，SetForegroundWindow 会被系统拒绝，
  // 所以先 AttachThreadInput 借用前台线程的输入状态，弹完立刻解开。
  const HWND foreground = ::GetForegroundWindow();
  const DWORD foreground_tid =
      (foreground != nullptr) ? ::GetWindowThreadProcessId(foreground, nullptr) : 0;
  const DWORD self_tid = ::GetCurrentThreadId();
  const bool attached =
      foreground_tid != 0 && foreground_tid != self_tid &&
      ::AttachThreadInput(self_tid, foreground_tid, TRUE) != FALSE;
  ::SetForegroundWindow(owner);
  const UINT command =
      ::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
                       anchor.x, anchor.y, 0, owner, nullptr);
  if (attached) ::AttachThreadInput(self_tid, foreground_tid, FALSE);
  ::DestroyMenu(menu);
  ::PostMessageW(owner, WM_NULL, 0, 0);
  ::DestroyWindow(owner);

  ProbeLog("menu-command", command, false);
  return command;
}

}  // namespace focus
