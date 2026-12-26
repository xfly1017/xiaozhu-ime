// ⚠️ 已停用（2026-10-26）：本模块不再参与构建。
//    托盘齿轮图标被「中/英」条目的右键菜单（tsf/FocusMenu.cpp）取代 ——
//    任务栏那个绿色图标是**系统的输入法选择器**，不是我们的设置入口；
//    再加一个托盘图标只会和系统那个重复。
//    文件保留仅作历史参考，不要重新加回 CMakeLists。

// tsf/FocusTray.cpp
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include "tsf/FocusTray.h"

#include <shellapi.h>

#include "tsf/FocusGuids.h"
#include "tsf/FocusLangBar.h"  // 图标工厂
#include "tsf/FocusProbe.h"

namespace focus {
namespace {

constexpr wchar_t kClassName[] = L"FocusTrayWnd";
constexpr UINT kSyncTimerId = 1;
constexpr UINT kSyncIntervalMs = 300;
constexpr UINT kTrayCallback = WM_APP + 21;

constexpr UINT kModeIconId = 1;
constexpr UINT kSettingsIconId = 2;

// explorer.exe 重启后，Shell 会广播 "TaskbarCreated"，所有托盘图标都会被清空。
// 收到它必须把本地状态重置并重新挂图标，否则进程还在、图标却永远消失。
UINT TaskbarCreatedMessage() {
  static const UINT message = ::RegisterWindowMessageW(L"TaskbarCreated");
  return message;
}

}  // namespace

FocusTray& FocusTray::Instance() {
  // 故意泄漏：DLL detach 时静态对象析构会调 DestroyWindow/Shell_NotifyIcon，
  // 那一刻 shell 与消息队列的状态都不可靠，宁可交给进程退出统一回收。
  static FocusTray* instance = new FocusTray();
  return *instance;
}

FocusTray::~FocusTray() { Destroy(); }

int FocusTray::IconSize() const {
  const int size = ::GetSystemMetrics(SM_CXSMICON);
  return (size >= 16) ? size : 16;
}

bool FocusTray::Attach(HINSTANCE instance, ITraySink* sink) {
  // 先登记 sink：同一线程重复 Attach 只换指针，绝不重复建窗口。
  const DWORD tid = ::GetCurrentThreadId();
  bool found = false;
  for (auto& entry : sinks_) {
    if (entry.thread_id == tid) {
      entry.sink = sink;
      found = true;
      break;
    }
  }
  if (!found) {
    SinkEntry entry;
    entry.thread_id = tid;
    entry.sink = sink;
    sinks_.push_back(entry);
  }
  ProbeLog("tray-attach", tid, false);

  if (alive()) return true;

  WNDCLASSEXW wc = {};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = &FocusTray::WndProc;
  wc.hInstance = instance;
  wc.lpszClassName = kClassName;
  if (::RegisterClassExW(&wc) == 0) {
    const DWORD err = ::GetLastError();
    if (err != ERROR_CLASS_ALREADY_EXISTS) return false;
  }

  // 消息窗口：不显示、不抢焦点，只用来接收托盘回调与定时器。
  hwnd_ = ::CreateWindowExW(WS_EX_TOOLWINDOW, kClassName, L"", WS_POPUP, 0, 0,
                            0, 0, nullptr, nullptr, instance, this);
  if (hwnd_ == nullptr) return false;

  ::SetTimer(hwnd_, kSyncTimerId, kSyncIntervalMs, nullptr);
  return true;
}

void FocusTray::Detach() {
  const DWORD tid = ::GetCurrentThreadId();
  for (auto it = sinks_.begin(); it != sinks_.end(); ++it) {
    if (it->thread_id == tid) {
      sinks_.erase(it);
      break;
    }
  }
  ProbeLog("tray-detach", static_cast<unsigned>(sinks_.size()),
           sinks_.empty());

  // 还有别的线程在用就保留窗口与图标，否则整体销毁。
  if (!sinks_.empty()) return;
  Destroy();
}

void FocusTray::Destroy() {
  if (hwnd_ != nullptr) {
    ::KillTimer(hwnd_, kSyncTimerId);
    RemoveIcons();
    ::SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
    ::DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
  if (mode_icon_ != nullptr) {
    ::DestroyIcon(mode_icon_);
    mode_icon_ = nullptr;
  }
  if (gear_icon_ != nullptr) {
    ::DestroyIcon(gear_icon_);
    gear_icon_ = nullptr;
  }
}

void FocusTray::SetAsciiMode(bool ascii) {
  if (ascii_ == ascii) return;
  ascii_ = ascii;
  RefreshModeIcon();
}

void FocusTray::RefreshModeIcon() {
  if (mode_icon_ != nullptr) {
    ::DestroyIcon(mode_icon_);
    mode_icon_ = nullptr;
  }
  mode_icon_ = CreateFocusModeIconSized(IconSize(), ascii_);
  if (!icons_added_ || hwnd_ == nullptr || mode_icon_ == nullptr) return;

  NOTIFYICONDATAW data = {};
  data.cbSize = sizeof(data);
  data.hWnd = hwnd_;
  data.uID = kModeIconId;
  data.uFlags = NIF_ICON | NIF_TIP;
  data.hIcon = mode_icon_;
  ::lstrcpynW(data.szTip, ascii_ ? L"专注输入法：英文" : L"专注输入法：中文", 128);
  ::Shell_NotifyIconW(NIM_MODIFY, &data);
}

bool FocusTray::AddIcons() {
  if (!alive()) return false;
  // 防御性幂等：图标已挂上就不再 NIM_ADD。
  // 实测（2026-10-26）：explorer 里 90 秒出现过 45 次 tray-add，但窗口只有 4 个、
  // 图标也只有 4 对 —— 说明重复图标来自**每个实例各建一个窗口**，
  // 不是 NIM_ADD 对同一个 key 叠加。这里保留判断只为杜绝无谓调用。
  if (icons_added_) return true;
  if (mode_icon_ == nullptr) mode_icon_ = CreateFocusModeIconSized(IconSize(), ascii_);
  if (gear_icon_ == nullptr) gear_icon_ = CreateFocusGearIconSized(IconSize());

  NOTIFYICONDATAW data = {};
  data.cbSize = sizeof(data);
  data.hWnd = hwnd_;
  data.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
  data.uCallbackMessage = kTrayCallback;

  data.uID = kModeIconId;
  data.hIcon = mode_icon_;
  ::lstrcpynW(data.szTip, ascii_ ? L"专注输入法：英文" : L"专注输入法：中文", 128);
  const BOOL mode_ok = ::Shell_NotifyIconW(NIM_ADD, &data);

  data.uID = kSettingsIconId;
  data.hIcon = gear_icon_;
  ::lstrcpynW(data.szTip, L"专注输入法设置", 128);
  const BOOL gear_ok = ::Shell_NotifyIconW(NIM_ADD, &data);

  icons_added_ = (mode_ok != FALSE) || (gear_ok != FALSE);
  ProbeLog("tray-add", (mode_ok ? 1u : 0u) | (gear_ok ? 2u : 0u),
           !(mode_ok && gear_ok));
  return icons_added_;
}

void FocusTray::RemoveIcons() {
  if (!icons_added_ || hwnd_ == nullptr) return;
  NOTIFYICONDATAW data = {};
  data.cbSize = sizeof(data);
  data.hWnd = hwnd_;
  data.uID = kModeIconId;
  ::Shell_NotifyIconW(NIM_DELETE, &data);
  data.uID = kSettingsIconId;
  ::Shell_NotifyIconW(NIM_DELETE, &data);
  icons_added_ = false;
  ProbeLog("tray-remove", 0, false);
}

void FocusTray::Sync() {
  // 只让「前台窗口所属进程」挂图标，否则每个宿主进程都会在右下角加一对。
  HWND foreground = ::GetForegroundWindow();
  DWORD pid = 0;
  if (foreground != nullptr) ::GetWindowThreadProcessId(foreground, &pid);
  const bool ours = (pid == ::GetCurrentProcessId());
  if (ours && !icons_added_) {
    AddIcons();
  } else if (!ours && icons_added_) {
    RemoveIcons();
  }
}

ITraySink* FocusTray::ActiveSink() {
  HWND foreground = ::GetForegroundWindow();
  DWORD tid = 0;
  if (foreground != nullptr) tid = ::GetWindowThreadProcessId(foreground, nullptr);
  for (auto& entry : sinks_) {
    if (entry.thread_id == tid && entry.sink != nullptr) return entry.sink;
  }
  // 前台线程没登记（例如点的是任务栏）→ 退回最后激活的那个。
  for (auto it = sinks_.rbegin(); it != sinks_.rend(); ++it) {
    if (it->sink != nullptr) return it->sink;
  }
  return nullptr;
}

void FocusTray::ShowMenu() {
  HMENU menu = ::CreatePopupMenu();
  if (menu == nullptr) return;
  ::AppendMenuW(menu, MF_STRING, kTrayOpenConfig, L"打开配置目录(&C)");
  ::AppendMenuW(menu, MF_STRING, kTrayOpenLog, L"打开日志目录(&L)");
  ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  ::AppendMenuW(menu, MF_STRING, kTrayAbout, L"关于专注输入法(&A)");

  POINT cursor = {};
  ::GetCursorPos(&cursor);
  // 不前置自己的话，点菜单外部不会收起（Win32 的老规矩）。
  ::SetForegroundWindow(hwnd_);
  const UINT command =
      ::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
                       cursor.x, cursor.y, 0, hwnd_, nullptr);
  ::DestroyMenu(menu);
  ::PostMessageW(hwnd_, WM_NULL, 0, 0);

  ITraySink* sink = ActiveSink();
  if (command != 0 && sink != nullptr) {
    sink->OnTrayCommand(static_cast<unsigned>(command));
  }
}

LRESULT CALLBACK FocusTray::WndProc(HWND hwnd, UINT msg, WPARAM wparam,
                                    LPARAM lparam) {
  FocusTray* self = reinterpret_cast<FocusTray*>(
      ::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (msg == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
    self = static_cast<FocusTray*>(create->lpCreateParams);
    ::SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                        reinterpret_cast<LONG_PTR>(self));
    if (self != nullptr) self->hwnd_ = hwnd;
  }
  if (self == nullptr) return ::DefWindowProcW(hwnd, msg, wparam, lparam);
  return self->HandleMessage(msg, wparam, lparam);
}

LRESULT FocusTray::HandleMessage(UINT msg, WPARAM wparam, LPARAM lparam) {
  // 必须放在 switch 之前：TaskbarCreated 是运行时注册的消息号，
  // 不是编译期常量，不能写进 case。
  if (msg != 0 && msg == TaskbarCreatedMessage()) {
    // Shell 换了新的一份，本地记的「已挂上」不再成立。
    icons_added_ = false;
    ProbeLog("tray-taskbar-created", 0, false);
    Sync();
    return 0;
  }

  switch (msg) {
    case WM_TIMER:
      if (wparam == kSyncTimerId) {
        Sync();
        return 0;
      }
      break;

    case kTrayCallback: {
      // 未设 NOTIFYICON_VERSION_4 时：wParam = 图标 uID，lParam = 鼠标消息。
      const UINT id = static_cast<UINT>(wparam);
      const UINT mouse = static_cast<UINT>(lparam);
      if (id == kModeIconId) {
        if (mouse == WM_LBUTTONUP) {
          ITraySink* sink = ActiveSink();
          if (sink != nullptr) sink->OnTrayToggleMode();
        }
      } else if (id == kSettingsIconId) {
        if (mouse == WM_LBUTTONUP || mouse == WM_RBUTTONUP) ShowMenu();
      }
      return 0;
    }

    case WM_ENDSESSION:
      // 注销/关机时窗口可能不再收到消息，主动摘掉图标避免残留。
      RemoveIcons();
      break;

    default:
      break;
  }
  return ::DefWindowProcW(hwnd_, msg, wparam, lparam);
}

}  // namespace focus
