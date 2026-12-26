// tools/tsf-host-test/host_test.cpp — 真实 TSF 宿主端到端测试
//
// 为什么需要它
// ------------
// 之前的测试全部在「引擎层」或「窗口自检」层面：能证明共享核心会打「你好」，
// 但不能证明 TSF 接入层真的把拼音送进宿主控件、删字后还能继续输入。
// 用户报的三个症状（只有字母没有候选 / 能选字 / 删几个字后打不了字）
// 全部落在这一层，而这一层此前**没有任何自动化覆盖**。
//
// 做法
// ----
// 1. 建一个普通 Win32 窗口 + 标准 EDIT 控件（与记事本同类控件）。
// 2. CoCreateInstance(CLSID_TF_ThreadMgr) + Activate，走真实 TSF 管理链路。
// 3. ITfInputProcessorProfileMgr::ActivateProfile 激活本输入法（仅本进程）。
// 4. SendInput 发真实键码（不是 WM_CHAR），让 TSF 的消息钩子照常拦截。
// 5. 组合态用 TSF 接口读（ITfContext::GetActiveComposition + ITfRange::GetText），
//    上屏结果用 WM_GETTEXT 读 —— 两者必须分开：
//    非 TSF 感知程序（EDIT / 记事本）由 CUAS 托管，组合串不在控件文本缓冲里，
//    WM_GETTEXT 只看得到已上屏文字。早期版本用 WM_GETTEXT 断言组合串，
//    得到的是假失败。
//
// ⚠️ 它会短暂抢占前台焦点（TSF 只处理前台线程的按键）。
//    窗口约 3 秒后自动关闭，不写注册表、不留残留。
//
// 用法：
//   focus_tsf_host_test.exe              跑全部断言
//   focus_tsf_host_test.exe --shot a.bmp 额外把宿主窗口 + 候选窗截图存盘
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00  // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
#include <windows.h>
#include <msctf.h>
#include <inputscope.h>
#include <tlhelp32.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "tsf/FocusGuids.h"

namespace {

HWND g_host = nullptr;
HWND g_edit = nullptr;
HWND g_candidate = nullptr;
DWORD g_self_pid = 0;
int g_failures = 0;
ITfThreadMgr* g_thread_mgr = nullptr;
TfClientId g_client_id = 0;
std::wstring g_shot_path;
bool g_bottom_input = false;
bool g_correction_test = false;
bool g_panel_test = false;
bool g_private_scope = false;

constexpr wchar_t kCandidateClass[] = L"FocusCandidateWindowV2";
constexpr LANGID kLangId = 0x0804;  // zh-CN

BOOL CALLBACK EnumProc(HWND hwnd, LPARAM) {
  DWORD pid = 0;
  ::GetWindowThreadProcessId(hwnd, &pid);
  if (pid != g_self_pid) return TRUE;
  wchar_t cls[128] = {};
  if (::GetClassNameW(hwnd, cls, 128) == 0) return TRUE;
  if (::lstrcmpW(cls, kCandidateClass) == 0 && ::IsWindowVisible(hwnd)) {
    g_candidate = hwnd;
  }
  return TRUE;
}

void DetectCandidate() {
  g_candidate = nullptr;
  ::EnumWindows(&EnumProc, 0);
}

void Pump(DWORD ms) {
  const ULONGLONG end = ::GetTickCount64() + ms;
  MSG msg;
  while (::GetTickCount64() < end) {
    while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      ::TranslateMessage(&msg);
      ::DispatchMessageW(&msg);
    }
    DetectCandidate();
    ::Sleep(5);
  }
  DetectCandidate();
}

std::wstring EditText() {
  wchar_t buf[1024] = {};
  ::SendMessageW(g_edit, WM_GETTEXT, 1023, reinterpret_cast<LPARAM>(buf));
  return std::wstring(buf);
}

void ClearEdit() {
  ::SendMessageW(g_edit, EM_SETSEL, 0, static_cast<LPARAM>(-1));
  ::SendMessageW(g_edit, WM_CLEAR, 0, 0);
  Pump(60);
}

void SendVk(WORD vk, bool down) {
  INPUT input = {};
  input.type = INPUT_KEYBOARD;
  input.ki.wVk = vk;
  input.ki.wScan = static_cast<WORD>(::MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
  input.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
  ::SendInput(1, &input, sizeof(input));
}

void PressVk(WORD vk, DWORD settle = 80) {
  SendVk(vk, true);
  ::Sleep(15);
  SendVk(vk, false);
  Pump(settle);
}

// Shift + 某键（例如 Shift+/ 出 ?、Shift+1 出 !）。
void PressShiftVk(WORD vk, DWORD settle = 160) {
  SendVk(VK_SHIFT, true);
  ::Sleep(15);
  SendVk(vk, true);
  ::Sleep(15);
  SendVk(vk, false);
  SendVk(VK_SHIFT, false);
  Pump(settle);
}

void TypeText(const wchar_t* text, DWORD per_char = 70) {
  for (const wchar_t* p = text; *p != L'\0'; ++p) {
    const SHORT scan = ::VkKeyScanW(*p);
    if (scan == -1) continue;
    const WORD vk = static_cast<WORD>(scan & 0xff);
    const bool need_shift = ((scan >> 8) & 1) != 0;
    if (need_shift) SendVk(VK_SHIFT, true);
    SendVk(vk, true);
    ::Sleep(10);
    SendVk(vk, false);
    if (need_shift) SendVk(VK_SHIFT, false);
    Pump(per_char);
  }
}

// ---- 组合态读取（TSF 接口，不依赖控件文本缓冲）---------------------------

class ReadSession : public ITfEditSession {
 public:
  ReadSession(ITfContext* context, std::wstring* out)
      : context_(context), out_(out) {
    context_->AddRef();
  }

  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
    if (ppv == nullptr) return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_ITfEditSession) {
      *ppv = static_cast<ITfEditSession*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  STDMETHODIMP_(ULONG) AddRef() override {
    return static_cast<ULONG>(::InterlockedIncrement(&ref_));
  }
  STDMETHODIMP_(ULONG) Release() override {
    const LONG n = ::InterlockedDecrement(&ref_);
    if (n == 0) delete this;
    return static_cast<ULONG>(n);
  }

  STDMETHODIMP DoEditSession(TfEditCookie ec) override {
    // 组合视图要从 ITfContextComposition::EnumCompositions 枚举
    // （ITfContext 本身没有组合相关成员）。
    ITfContextComposition* compositions = nullptr;
    if (FAILED(context_->QueryInterface(
            IID_ITfContextComposition,
            reinterpret_cast<void**>(&compositions))) ||
        compositions == nullptr) {
      return S_OK;
    }
    IEnumITfCompositionView* views = nullptr;
    if (SUCCEEDED(compositions->EnumCompositions(&views)) && views != nullptr) {
      ITfCompositionView* view = nullptr;
      ULONG view_count = 0;
      if (SUCCEEDED(views->Next(1, &view, &view_count)) && view != nullptr) {
        ITfRange* range = nullptr;
        if (SUCCEEDED(view->GetRange(&range)) && range != nullptr) {
          wchar_t buf[256] = {};
          ULONG fetched = 0;
          if (SUCCEEDED(range->GetText(ec, 0, buf, 255, &fetched))) {
            std::wstring text(buf, fetched);
            while (!text.empty() && text.back() == L'\0') text.pop_back();
            *out_ = text;
          }
          range->Release();
        }
        view->Release();
      }
      views->Release();
    }
    compositions->Release();
    return S_OK;
  }

 private:
  ~ReadSession() { context_->Release(); }

  LONG ref_ = 1;
  ITfContext* context_ = nullptr;
  std::wstring* out_ = nullptr;
};

std::wstring CompositionText() {
  std::wstring text;
  ITfDocumentMgr* docmgr = nullptr;
  if (g_thread_mgr == nullptr ||
      FAILED(g_thread_mgr->GetFocus(&docmgr)) || docmgr == nullptr) {
    return text;
  }
  ITfContext* context = nullptr;
  if (FAILED(docmgr->GetTop(&context)) || context == nullptr) {
    docmgr->Release();
    return text;
  }
  ReadSession* session = new ReadSession(context, &text);
  HRESULT session_result = S_OK;
  context->RequestEditSession(g_client_id, session, TF_ES_READ | TF_ES_SYNC,
                              &session_result);
  session->Release();
  context->Release();
  docmgr->Release();
  return text;
}

// ---- 截图（用于人工核对拼音是否可见、候选窗布局）------------------------

void SaveBmp(const std::wstring& path, const RECT& area) {
  const int width = area.right - area.left;
  const int height = area.bottom - area.top;
  if (width <= 0 || height <= 0) return;

  HDC screen = ::GetDC(nullptr);
  HDC memory = ::CreateCompatibleDC(screen);
  HBITMAP bitmap = ::CreateCompatibleBitmap(screen, width, height);
  HGDIOBJ old = ::SelectObject(memory, bitmap);
  ::BitBlt(memory, 0, 0, width, height, screen, area.left, area.top, SRCCOPY);
  ::SelectObject(memory, old);

  BITMAPINFO info = {};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = width;
  info.bmiHeader.biHeight = height;  // 正数：自下而上，正好是 BMP 要求
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 24;
  info.bmiHeader.biCompression = BI_RGB;

  const int stride = ((width * 3 + 3) / 4) * 4;
  const int image_bytes = stride * height;
  std::string pixels(static_cast<size_t>(image_bytes), '\0');
  ::GetDIBits(memory, bitmap, 0, static_cast<UINT>(height), &pixels[0], &info,
              DIB_RGB_COLORS);

  BITMAPFILEHEADER header = {};
  header.bfType = 0x4D42;  // 'BM'
  header.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
  header.bfSize = header.bfOffBits + static_cast<DWORD>(image_bytes);

  HANDLE file = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file != INVALID_HANDLE_VALUE) {
    DWORD written = 0;
    ::WriteFile(file, &header, sizeof(header), &written, nullptr);
    ::WriteFile(file, &info.bmiHeader, sizeof(BITMAPINFOHEADER), &written,
                nullptr);
    ::WriteFile(file, &pixels[0], static_cast<DWORD>(pixels.size()), &written,
                nullptr);
    ::CloseHandle(file);
    std::printf("INFO screenshot -> %ls\n", path.c_str());
  }

  ::DeleteObject(bitmap);
  ::DeleteDC(memory);
  ::ReleaseDC(nullptr, screen);
}

void CaptureShot() {
  if (g_shot_path.empty()) return;
  RECT area = {};
  ::GetWindowRect(g_host, &area);
  if (g_candidate != nullptr) {
    RECT candidate = {};
    ::GetWindowRect(g_candidate, &candidate);
    area.left = (std::min)(area.left, candidate.left);
    area.top = (std::min)(area.top, candidate.top);
    area.right = (std::max)(area.right, candidate.right);
    area.bottom = (std::max)(area.bottom, candidate.bottom);
  }
  area.left -= 4;
  area.top -= 4;
  area.right += 4;
  area.bottom += 4;
  SaveBmp(g_shot_path, area);

  // 语言栏条目由系统画在任务栏里，不在本进程窗口树中，截图拍不到；
  // 这里只截宿主窗口 + 候选窗。语言栏的存在性由下面的断言用
  // ITfLangBarItemMgr::GetItem 校验。
}

// ---- 断言输出（避免中文在非 UTF-8 控制台被吞掉，统一打码点）-------------

// librime 的 preedit 用空格分隔音节（"ni hao" / "xi an"），
// 这个空格是方案自带的分音节符，不是缺陷 —— 比 "xian" 更能区分「西安 / 先」。
// 所以断言组合串时忽略空格，只校验音节内容。
std::wstring StripSpaces(std::wstring s) {
  std::wstring out;
  for (wchar_t c : s) {
    if (c != L' ' && c != L'\'') out += c;
  }
  return out;
}

std::string CodePoints(const std::wstring& s) {  std::string out;
  char item[16] = {};
  for (wchar_t c : s) {
    sprintf_s(item, "%04X ", static_cast<unsigned>(c));
    out += item;
  }
  if (!out.empty()) out.pop_back();
  return out;
}

void Check(const char* name, bool ok, const std::wstring& actual,
           const wchar_t* expected) {
  if (ok) {
    std::printf("PASS %-28s [%s]\n", name, CodePoints(actual).c_str());
  } else {
    ++g_failures;
    std::printf("FAIL %-28s actual=[%s] expected=[%s]\n", name,
                CodePoints(actual).c_str(),
                CodePoints(std::wstring(expected)).c_str());
  }
}

void CheckText(const char* name, bool ok) {
  if (ok) {
    std::printf("PASS %-28s\n", name);
  } else {
    ++g_failures;
    std::printf("FAIL %-28s\n", name);
  }
}

std::wstring RegisteredFocusDll();

std::wstring LoadedFocusDll() {
  const std::wstring registered = RegisteredFocusDll();
  const HANDLE snapshot = ::CreateToolhelp32Snapshot(TH32CS_SNAPMODULE,
                                                     ::GetCurrentProcessId());
  if (snapshot == INVALID_HANDLE_VALUE) return {};
  MODULEENTRY32W entry = {};
  entry.dwSize = sizeof(entry);
  std::wstring path;
  if (::Module32FirstW(snapshot, &entry)) {
    do {
      const std::wstring name = entry.szModule;
      if (name.rfind(L"focus_tsf", 0) == 0 &&
          name.size() >= 4 && name.compare(name.size() - 4, 4, L".dll") == 0 &&
          ::lstrcmpiW(entry.szExePath, registered.c_str()) == 0) {
        path = entry.szExePath;
        break;
      }
    } while (::Module32NextW(snapshot, &entry));
  }
  ::CloseHandle(snapshot);
  return path;
}

std::wstring RegisteredFocusDll() {
  wchar_t clsid[40] = {};
  if (::StringFromGUID2(focus::kClsidTip, clsid, 40) == 0) return {};
  const std::wstring key = std::wstring(L"CLSID\\") + clsid + L"\\InprocServer32";
  wchar_t path[32768] = {};
  DWORD bytes = sizeof(path);
  if (::RegGetValueW(HKEY_CLASSES_ROOT, key.c_str(), nullptr, RRF_RT_REG_SZ,
                     nullptr, path, &bytes) != ERROR_SUCCESS) return {};
  return path;
}

LRESULT CALLBACK HostProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_DESTROY:
      ::PostQuitMessage(0);
      return 0;
    case WM_SIZE:
      if (g_edit != nullptr) {
        ::MoveWindow(g_edit, 12, 12, LOWORD(lp) - 24, HIWORD(lp) - 24, TRUE);
      }
      return 0;
    default:
      break;
  }
  return ::DefWindowProcW(hwnd, msg, wp, lp);
}

bool CreateHostWindow() {
  WNDCLASSEXW wc = {};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = &HostProc;
  wc.hInstance = ::GetModuleHandleW(nullptr);
  wc.hCursor = ::LoadCursorW(nullptr, IDC_IBEAM);
  wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
  wc.lpszClassName = L"FocusTsfHostTest";
  if (::RegisterClassExW(&wc) == 0) return false;

  g_host = ::CreateWindowExW(0, wc.lpszClassName, L"FocusInput TSF E2E",
                             WS_OVERLAPPEDWINDOW | WS_VISIBLE, 140, 140, 560,
                             260, nullptr, nullptr, wc.hInstance, nullptr);
  if (g_host == nullptr) return false;

  if (g_bottom_input) {
    MONITORINFO monitor{}; monitor.cbSize = sizeof(monitor);
    ::GetMonitorInfoW(::MonitorFromWindow(g_host, MONITOR_DEFAULTTONEAREST), &monitor);
    ::SetWindowPos(g_host, nullptr, monitor.rcWork.left + 140, monitor.rcWork.bottom - 140,
                   560, 140, SWP_NOZORDER | SWP_NOACTIVATE);
  }

  g_edit = ::CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                             WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP |
                                 ES_MULTILINE | ES_AUTOHSCROLL | ES_NOHIDESEL,
                             12, 12, 520, 200, g_host, nullptr, wc.hInstance,
                             nullptr);
  if (g_edit == nullptr) return false;
  if (g_private_scope) {
    const HMODULE module = ::LoadLibraryW(L"msctf.dll");
    using SetScope = HRESULT (WINAPI*)(HWND, InputScope);
    const auto set_scope = module ? reinterpret_cast<SetScope>(::GetProcAddress(module, "SetInputScope")) : nullptr;
    const bool assigned = set_scope && SUCCEEDED(set_scope(g_edit, IS_PRIVATE));
    if (module) ::FreeLibrary(module);
    CheckText("private-input-scope-assigned", assigned);
  }
  if (g_bottom_input) {
    RECT client{}; ::GetClientRect(g_host, &client);
    ::SetWindowPos(g_edit, nullptr, 12, (std::max)(0L, client.bottom - 28),
                   client.right - 24, 24, SWP_NOZORDER | SWP_NOACTIVATE);
  }

  ::ShowWindow(g_host, SW_SHOW);

  // 后台进程默认没有「设置前台窗口」的权限（前台锁）。
  // 标准做法：临时共享输入队列 + AllowSetForegroundWindow，再抢前台。
  ::AllowSetForegroundWindow(ASFW_ANY);
  HWND previous = ::GetForegroundWindow();
  const DWORD previous_thread =
      previous != nullptr ? ::GetWindowThreadProcessId(previous, nullptr) : 0;
  const DWORD self_thread = ::GetCurrentThreadId();
  if (previous_thread != 0 && previous_thread != self_thread) {
    ::AttachThreadInput(self_thread, previous_thread, TRUE);
  }
  ::SetForegroundWindow(g_host);
  ::BringWindowToTop(g_host);
  ::SetFocus(g_edit);
  if (previous_thread != 0 && previous_thread != self_thread) {
    ::AttachThreadInput(self_thread, previous_thread, FALSE);
  }
  Pump(250);

  if (::GetForegroundWindow() != g_host) {
    wchar_t station[128] = {};
    wchar_t desktop[128] = {};
    ::GetUserObjectInformationW(::GetProcessWindowStation(), UOI_NAME, station,
                                sizeof(station), nullptr);
    ::GetUserObjectInformationW(::GetThreadDesktop(::GetCurrentThreadId()),
                                UOI_NAME, desktop, sizeof(desktop), nullptr);
    std::printf("INFO station=W\\%ls desktop=%ls foreground=%p host=%p\n",
                station, desktop, static_cast<void*>(::GetForegroundWindow()),
                static_cast<void*>(g_host));
    return false;
  }
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  ::SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  ::SetConsoleOutputCP(CP_UTF8);
  bool probe_dll = false;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--panel-test") == 0) {
      g_panel_test = true;
      continue;
    }
    if (std::strcmp(argv[i], "--private-scope") == 0) {
      g_private_scope = true;
      continue;
    }
    if (std::strcmp(argv[i], "--correction-test") == 0) {
      g_correction_test = true;
      continue;
    }
    if (std::strcmp(argv[i], "--bottom-input") == 0) {
      g_bottom_input = true;
      continue;
    }
    if (std::strcmp(argv[i], "--probe-dll") == 0) {
      probe_dll = true;
      continue;
    }
    if (std::strcmp(argv[i], "--shot") == 0 && i + 1 < argc) {
      const int length = ::MultiByteToWideChar(CP_UTF8, 0, argv[i + 1], -1,
                                               nullptr, 0);
      g_shot_path.resize(static_cast<size_t>(length > 0 ? length - 1 : 0));
      if (length > 1) {
        ::MultiByteToWideChar(CP_UTF8, 0, argv[i + 1], -1, &g_shot_path[0],
                              length);
      }
      ++i;
    }
  }

  const HRESULT com = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (FAILED(com)) {
    std::printf("FAIL CoInitializeEx 0x%08lx\n",
                static_cast<unsigned long>(com));
    return 2;
  }

  if (!CreateHostWindow()) {
    std::printf("FAIL 无法创建前台测试窗口（TSF 只处理前台线程）\n");
    ::CoUninitialize();
    return 3;
  }
  g_self_pid = ::GetCurrentProcessId();
  std::printf("INFO pid=%lu\n", g_self_pid);

  HRESULT hr = ::CoCreateInstance(CLSID_TF_ThreadMgr, nullptr,
                                  CLSCTX_INPROC_SERVER, IID_ITfThreadMgr,
                                  reinterpret_cast<void**>(&g_thread_mgr));
  if (FAILED(hr) || g_thread_mgr == nullptr) {
    std::printf("FAIL CoCreateInstance(CLSID_TF_ThreadMgr) 0x%08lx\n",
                static_cast<unsigned long>(hr));
    return 4;
  }

  hr = g_thread_mgr->Activate(&g_client_id);
  std::printf("INFO TSF Activate hr=0x%08lx clientId=%u\n",
              static_cast<unsigned long>(hr), g_client_id);
  if (FAILED(hr)) return 5;

  ITfInputProcessorProfileMgr* profiles = nullptr;
  hr = g_thread_mgr->QueryInterface(
      IID_ITfInputProcessorProfileMgr, reinterpret_cast<void**>(&profiles));
  if (FAILED(hr) || profiles == nullptr) {
    // 线程管理器不一定暴露档案管理器；官方入口是 CLSID_TF_InputProcessorProfiles。
    hr = ::CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr,
                            CLSCTX_INPROC_SERVER,
                            IID_ITfInputProcessorProfileMgr,
                            reinterpret_cast<void**>(&profiles));
  }
  if (FAILED(hr) || profiles == nullptr) {
    std::printf("FAIL 取 ITfInputProcessorProfileMgr 0x%08lx\n",
                static_cast<unsigned long>(hr));
    return 6;
  }

  // 只对本进程激活，不改用户全局输入法状态。
  hr = profiles->ActivateProfile(
      TF_PROFILETYPE_INPUTPROCESSOR, kLangId, focus::kClsidTip,
      focus::kProfileFocusZh, nullptr,
      TF_IPPMF_FORPROCESS | TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE);
  std::printf("INFO ActivateProfile hr=0x%08lx\n",
              static_cast<unsigned long>(hr));
  Pump(300);
  if (FAILED(hr)) {
    std::printf("FAIL 激活输入法档案失败（先确认已执行 install_tsf.ps1）\n");
    return 7;
  }

  const std::wstring loaded_dll = LoadedFocusDll();
  const std::wstring registered_dll = RegisteredFocusDll();
  std::wprintf(L"INFO loaded DLL=%ls registered DLL=%ls\n",
               loaded_dll.c_str(), registered_dll.c_str());
  CheckText("loaded-dll-matches-registration",
            !loaded_dll.empty() && !registered_dll.empty() &&
                ::lstrcmpiW(loaded_dll.c_str(), registered_dll.c_str()) == 0);
  if (probe_dll) {
    profiles->Release();
    g_thread_mgr->Deactivate();
    g_thread_mgr->Release();
    ::DestroyWindow(g_host);
    ::CoUninitialize();
    return g_failures == 0 ? 0 : 1;
  }

  // Profile activation can briefly move the foreground to a TSF system window.
  // Restore the verified test host before sending any global keyboard events.
  const HWND previous_input = ::GetForegroundWindow();
  const DWORD previous_thread = previous_input
      ? ::GetWindowThreadProcessId(previous_input, nullptr) : 0;
  const DWORD self_thread = ::GetCurrentThreadId();
  if (previous_thread && previous_thread != self_thread)
    ::AttachThreadInput(self_thread, previous_thread, TRUE);
  ::SetForegroundWindow(g_host);
  ::BringWindowToTop(g_host);
  ::SetFocus(g_edit);
  if (previous_thread && previous_thread != self_thread)
    ::AttachThreadInput(self_thread, previous_thread, FALSE);
  Pump(120);
  const HWND foreground = ::GetForegroundWindow();
  const HWND focus = ::GetFocus();
  std::printf("INFO before-input foreground=%p host=%p focus=%p edit=%p\n",
              static_cast<void*>(foreground), static_cast<void*>(g_host),
              static_cast<void*>(focus), static_cast<void*>(g_edit));
  TF_INPUTPROCESSORPROFILE active_profile = {};
  const HRESULT active_hr = profiles->GetActiveProfile(GUID_TFCAT_TIP_KEYBOARD,
                                                       &active_profile);
  std::printf("INFO active-profile hr=0x%08lx focus=%d\n",
              static_cast<unsigned long>(active_hr),
              SUCCEEDED(active_hr) && IsEqualGUID(active_profile.clsid, focus::kClsidTip));
  if (foreground != g_host || focus != g_edit) {
    std::printf("FAIL test host lost input focus before typing\n");
    return 8;
  }

  if (g_panel_test) {
    TypeText(L"ni");
    RECT compact{}, expanded{};
    CheckText("panel-visible", g_candidate != nullptr);
    GetWindowRect(g_candidate,&compact);
    if(!g_shot_path.empty()) { RECT shot=compact; InflateRect(&shot,14,14); SaveBmp(g_shot_path + L".compact.bmp",shot); }
    PressVk(VK_DOWN,150);
    GetWindowRect(g_candidate,&expanded);
    CheckText("down-expands-fixed-width", expanded.right-expanded.left == compact.right-compact.left && expanded.bottom-expanded.top > compact.bottom-compact.top);
    if(!g_shot_path.empty()) { RECT shot=expanded; InflateRect(&shot,14,14); SaveBmp(g_shot_path + L".expanded.bmp",shot); }
    PressVk(VK_UP,150);
    RECT collapsed{}; GetWindowRect(g_candidate,&collapsed);
    CheckText("up-to-first-collapses", collapsed.bottom-collapsed.top == compact.bottom-compact.top);
    PressVk(VK_NEXT,150);
    GetWindowRect(g_candidate,&expanded);
    CheckText("pagedown-expands", expanded.bottom-expanded.top > compact.bottom-compact.top);
    PressVk('1',150);
    CheckText("active-row-number-selects", !EditText().empty() && EditText()!=L"你");
    PressVk(VK_ESCAPE,100);
    ClearEdit();
    TypeText(L"ni"); PressVk(VK_NEXT,100); PressVk(VK_PRIOR,100); PressVk('1',100);
    Check("first-row-number-selects", EditText()==L"你",EditText(),L"你");
    profiles->Release(); g_thread_mgr->Deactivate(); g_thread_mgr->Release();
    DestroyWindow(g_host); CoUninitialize();
    return g_failures == 0 ? 0 : 1;
  }
  if (g_correction_test) {
    wchar_t isolated[MAX_PATH] = {};
    const DWORD length = ::GetEnvironmentVariableW(L"FOCUS_TSF_TEST_USER_DIR", isolated, MAX_PATH);
    CheckText("isolated-correction-directory", length > 0 && length < MAX_PATH);
    if (length > 0 && length < MAX_PATH) {
      for (int i = 0; i < 3; ++i) {
        ClearEdit(); TypeText(L"meiyuo");
        PressVk(VK_BACK, 100); PressVk(VK_BACK, 100);
        TypeText(L"ou"); PressVk('1', 180);
        Check("corrected-code-commit", EditText() == L"没有", EditText(), L"没有");
      }
      ClearEdit(); TypeText(L"meiyuo"); PressVk('1', 180);
      if (g_private_scope) CheckText("private-scope-does-not-learn", EditText() != L"没有");
      else Check("personal-correction-after-three", EditText() == L"没有", EditText(), L"没有");
    }
    profiles->Release(); g_thread_mgr->Deactivate(); g_thread_mgr->Release();
    ::DestroyWindow(g_host); ::CoUninitialize();
    return g_failures == 0 ? 0 : 1;
  }

  // ---- 1. 组合态：拼音必须作为 TSF 组合进文档 -------------------------
  TypeText(L"nihao");
  std::wstring composition = CompositionText();
  Check("composition-in-document", StripSpaces(composition) == L"nihao", composition,
        L"nihao");
  CheckText("candidate-window-visible", g_candidate != nullptr);
  if (g_bottom_input && g_candidate) {
    GUITHREADINFO info{}; info.cbSize = sizeof(info);
    const bool caret_available = ::GetGUIThreadInfo(::GetCurrentThreadId(), &info) && info.hwndCaret;
    CheckText("bottom-input-caret-available", caret_available);
    if (caret_available) {
      POINT top{info.rcCaret.left, info.rcCaret.top};
      ::ClientToScreen(info.hwndCaret, &top);
      RECT candidate{}; ::GetWindowRect(g_candidate, &candidate);
      CheckText("bottom-candidate-above-input", candidate.bottom < top.y);
    }
  }
  CaptureShot();

  // ---- 2. 空格上屏 ----------------------------------------------------
  PressVk(VK_SPACE, 160);
  std::wstring committed = EditText();
  Check("commit-nihao", committed == L"你好", committed, L"你好");

  // ---- 3. 删空拼音 ----------------------------------------------------
  ClearEdit();
  TypeText(L"nihao");
  for (int i = 0; i < 5; ++i) PressVk(VK_BACK, 70);
  std::wstring after_back = CompositionText();
  std::wstring edit_after_back = EditText();
  Check("backspace-clears-composition", after_back.empty(), after_back, L"");
  Check("backspace-leaves-no-text", edit_after_back.empty(), edit_after_back,
        L"");

  // ---- 4. 删空后必须还能继续打字（用户报的「打不了字」）-------------
  TypeText(L"zhongguo");
  std::wstring composition4 = CompositionText();
  Check("type-after-backspace", StripSpaces(composition4) == L"zhongguo", composition4,
        L"zhongguo");
  PressVk(VK_SPACE, 180);
  std::wstring committed4 = EditText();
  Check("commit-after-backspace", committed4 == L"中国", committed4, L"中国");

  // ---- 5. Esc 取消 ----------------------------------------------------
  ClearEdit();
  TypeText(L"nihao");
  PressVk(VK_ESCAPE, 140);
  std::wstring after_esc = CompositionText();
  std::wstring edit_after_esc = EditText();
  Check("escape-cancels-composition", after_esc.empty(), after_esc, L"");
  Check("escape-leaves-no-text", edit_after_esc.empty(), edit_after_esc, L"");

  // ---- 6. 取消后仍可输入 ---------------------------------------------
  TypeText(L"nihao");
  PressVk(VK_SPACE, 180);
  std::wstring committed6 = EditText();
  Check("commit-after-escape", committed6 == L"你好", committed6, L"你好");

  // ---- 7. 中文模式标点：逗号必须输出中文逗号 -------------------------
  ClearEdit();
  PressVk(VK_OEM_COMMA, 180);
  std::wstring punct_cn = EditText();
  Check("punct-chinese-comma", punct_cn == L"，", punct_cn, L"，");

  // Shift 组合键上的标点：? 和 ! 也要转全角
  ClearEdit();
  PressShiftVk(VK_OEM_2, 180);
  std::wstring punct_q = EditText();
  Check("punct-chinese-question", punct_q == L"？", punct_q, L"？");

  ClearEdit();
  PressShiftVk('1', 180);
  std::wstring punct_bang = EditText();
  Check("punct-chinese-bang", punct_bang == L"！", punct_bang, L"！");

  // ---- 7b. 回车原文 / 句点原文 / 空组合数字直通 ----------------------
  // 这四条对应 ZhuLife/docs/input-regression-contract.md 的 URL-01 与
  // 「中文组合回车提交原码」。旧产物在这里会选词、把句点变成「。」。
  ClearEdit();
  TypeText(L"nihao");
  PressVk(VK_RETURN, 200);
  Check("enter-commits-raw-code", EditText() == L"nihao", EditText(), L"nihao");

  ClearEdit();
  TypeText(L"xiaomi");
  PressVk(VK_OEM_PERIOD, 160);
  TypeText(L"com");
  PressVk(VK_RETURN, 200);
  Check("url-dot-literal-commit", EditText() == L"xiaomi.com", EditText(),
        L"xiaomi.com");

  ClearEdit();
  TypeText(L"xiaomi");
  PressVk(VK_OEM_PERIOD, 160);
  PressVk(VK_BACK, 180);
  Check("literal-backspace-restores-candidates",
        g_candidate != nullptr && StripSpaces(CompositionText()) == L"xiaomi",
        CompositionText(), L"xiaomi");
  PressVk(VK_ESCAPE, 140);
  ClearEdit();

  PressVk(VK_OEM_PERIOD, 200);
  Check("period-empty-dot", EditText() == L"。", EditText(), L"。" );

  ClearEdit();
  TypeText(L"5");
  Check("digit-passthrough-empty", EditText() == L"5", EditText(), L"5");

  // ---- 8. 单按 Shift 切英文，字母直出 + 标点保持半角 ----------------
  ClearEdit();
  PressVk(VK_SHIFT, 180);  // 切到英文
  TypeText(L"abc");
  std::wstring ascii_text = EditText();
  Check("shift-toggles-ascii", ascii_text == L"abc", ascii_text, L"abc");

  ClearEdit();
  PressVk(VK_OEM_COMMA, 180);
  std::wstring punct_en = EditText();
  Check("punct-english-comma", punct_en == L",", punct_en, L",");
  ClearEdit();
  TypeText(L"AbC");
  Check("shift-chord-keeps-ascii", EditText() == L"AbC", EditText(), L"AbC");
  ClearEdit();
  PressVk(VK_RSHIFT, 180);
  PressVk(VK_OEM_COMMA, 180);
  Check("right-shift-toggles-chinese", EditText() == L"，", EditText(), L"，");
  ClearEdit();
  PressVk(VK_LSHIFT, 180);
  PressVk(VK_OEM_COMMA, 180);
  Check("left-shift-toggles-ascii", EditText() == L",", EditText(), L",");
  PressVk(VK_SHIFT, 180);  // 切回中文

#ifdef FOCUS_ENABLE_MATURE_CORE
  ClearEdit();
  TypeText(L"biijaoqiang");
  PressVk(VK_SPACE, 180);
  Check("mature-typo-commit", EditText() == L"比较强", EditText(), L"比较强");
  ClearEdit();
  TypeText(L"appshang");
  PressVk(VK_SPACE, 180);
  Check("mature-mixed-commit", EditText() == L"app上", EditText(), L"app上");
  ClearEdit();
  TypeText(L"8");
  Check("standalone-digit-direct", EditText() == L"8", EditText(), L"8");
  ClearEdit();
  PressVk(VK_OEM_PERIOD, 180);
  Check("standalone-chinese-period", EditText() == L"\u3002", EditText(), L"\u3002");
  ClearEdit();
  TypeText(L"xiaomi.com");
  PressVk(VK_RETURN, 180);
  Check("domain-return-raw", EditText() == L"xiaomi.com", EditText(), L"xiaomi.com");
  ClearEdit();
  TypeText(L"xiaomi.cn/1");
  PressVk(VK_RETURN, 180);
  Check("domain-keeps-ascii-digit", EditText() == L"xiaomi.cn/1", EditText(), L"xiaomi.cn/1");
  ClearEdit();
  TypeText(L"nihao");
  PressVk(VK_RETURN, 180);
  Check("mature-return-raw", EditText() == L"nihao", EditText(), L"nihao");
#endif

  // ---- 9. 语言栏：GUID_LBI_INPUTMODE 条目已注册 ----------------------
  //
  // 语言栏条目由系统进程绘制，本进程没法 FindWindow；能验证的是
  // 「已通过 ITfLangBarItemMgr 注册成功」。GUID 与 FocusLangBar.cpp 一致。
  // 注意：Win8 起只有 GUID_LBI_INPUTMODE 会被系统显示，其他 GUID 会被忽略，
  // 所以这里只断言这一个条目（设置入口走托盘，不在这条链路上）。
  constexpr GUID kModeItemGuid = {
      0x2c77a81e, 0x41cc, 0x4178,
      {0xa3, 0xa7, 0x5f, 0x8a, 0x98, 0x75, 0x68, 0xe6}};

  ITfLangBarItemMgr* langbar = nullptr;
  const HRESULT hr_langbar = g_thread_mgr->QueryInterface(
      IID_ITfLangBarItemMgr, reinterpret_cast<void**>(&langbar));
  const bool langbar_ok = SUCCEEDED(hr_langbar) && langbar != nullptr;
  Check("langbar-manager", langbar_ok, langbar_ok ? L"1" : L"0", L"1");

  if (langbar_ok) {
    ITfLangBarItem* item = nullptr;
    const bool mode_ok =
        SUCCEEDED(langbar->GetItem(kModeItemGuid, &item)) && item != nullptr;
    Check("langbar-mode-item", mode_ok, mode_ok ? L"1" : L"0", L"1");
    if (item != nullptr) item->Release();
    langbar->Release();
  }

  profiles->Release();
  g_thread_mgr->Deactivate();
  g_thread_mgr->Release();
  ::DestroyWindow(g_host);
  ::CoUninitialize();

  std::printf("\n%s  失败项=%d\n",
              g_failures == 0 ? "ALL PASS" : "HAS FAILURE", g_failures);
  return g_failures == 0 ? 0 : 1;
}
