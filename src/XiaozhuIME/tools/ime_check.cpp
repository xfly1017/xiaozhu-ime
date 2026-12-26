// 在真实 TSF 窗口里检查小住（官方 Weasel 客户端）。
// ime_check.exe <日志> <模式>
#define NOMINMAX
#include <windows.h>
#include <imm.h>
#include <msctf.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#pragma comment(lib, "imm32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
// uuid.lib: CLSID_TF_ThreadMgr / IID_ITfCandidateListUIElement 等符号。
// oleaut32.lib: SysFreeString / SysStringLen（BSTR）。
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "oleaut32.lib")

// CLSID_TF_InputProcessorProfiles / GUID_TFCAT_TIP_KEYBOARD / CLSID_TF_ThreadMgr 等
// CLSID/IID 符号由 uuid.lib 提供，这里不再手写定义，避免与 uuid.lib 重复符号。

// 定义在文件后半段（全局作用域），此处前置声明供匿名命名空间内的函数调用。
bool HasCandidates();

namespace {
constexpr CLSID kWeasel = {0xA3F4CDED, 0xB1E9, 0x41EE, {0x9C, 0xA6, 0x7B, 0x4D, 0x0D, 0xE6, 0xCB, 0x0A}};
constexpr GUID kProfile = {0x3D02CAB6, 0x2B8E, 0x4781, {0xBA, 0x20, 0x1C, 0x92, 0x67, 0x52, 0x94, 0x67}};

HWND g_main = nullptr;
HWND g_edit = nullptr;
std::wstring g_allowed_title;
HWND g_allowed_hwnd = nullptr;
std::ofstream g_log;
bool g_caps = false;

std::string Utf8(const std::wstring& text) {
    if (text.empty()) return {};
    int bytes = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(bytes, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), bytes, nullptr, nullptr);
    return out;
}

// 裁剪首尾空白（含全角空格）。候选文字带上排版用尾随空格，上屏文字不带。
std::wstring TrimWs(const std::wstring& text) {
    size_t begin = 0;
    size_t end = text.size();
    auto space = [](wchar_t c) {
        // ITfCandidateListUIElement::GetString 的 BSTR 尾部常带一个 NUL，
        // 那是长度内的填充字符，不是候选内容，必须一并裁掉。
        return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == 0x3000 || c == 0xA0 || c == 0x0000;
    };
    while (begin < end && space(text[begin])) ++begin;
    while (end > begin && space(text[end - 1])) --end;
    return text.substr(begin, end - begin);
}

std::wstring Widen(const std::string& text) {
    if (text.empty()) return {};
    int chars = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(chars, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), chars);
    return out;
}

void Log(const std::string& line) {
    g_log << line << "\n";
    g_log.flush();
}

double NowMs() {
    static LARGE_INTEGER freq = [] {
        LARGE_INTEGER value{};
        QueryPerformanceFrequency(&value);
        return value;
    }();
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return static_cast<double>(now.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
}

void Pump() {
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

void Wait(int ms) {
    DWORD end = GetTickCount() + ms;
    while (GetTickCount() < end) {
        Pump();
        Sleep(10);
    }
}

std::wstring ReadText() {
    int chars = GetWindowTextLengthW(g_edit);
    std::wstring text(chars + 1, L'\0');
    GetWindowTextW(g_edit, &text[0], chars + 1);
    text.resize(wcslen(text.c_str()));
    return text;
}

std::wstring ReadComposition() {
    HIMC context = ImmGetContext(g_edit);
    if (!context) return {};
    LONG bytes = ImmGetCompositionStringW(context, GCS_COMPSTR, nullptr, 0);
    std::wstring text;
    if (bytes > 0) {
        text.resize(bytes / sizeof(wchar_t));
        ImmGetCompositionStringW(context, GCS_COMPSTR, &text[0], bytes);
    }
    ImmReleaseContext(g_edit, context);
    return text;
}

void ClearText() { SetWindowTextW(g_edit, L""); }

void Tap(WORD key) {
    INPUT input[2]{};
    input[0].type = INPUT_KEYBOARD;
    input[0].ki.wVk = key;
    input[1].type = INPUT_KEYBOARD;
    input[1].ki.wVk = key;
    input[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, input, sizeof(INPUT));
    Pump();
}

WORD LetterKey(wchar_t ch) {
    if (ch >= L'a' && ch <= L'z') return static_cast<WORD>(ch - L'a' + L'A');
    if (ch >= L'A' && ch <= L'Z') return static_cast<WORD>(ch);
    return static_cast<WORD>(ch);
}

bool OwnForeground() {
    wchar_t title[512]{};
    GetWindowTextW(GetForegroundWindow(), title, 512);
    if (g_allowed_hwnd) return GetForegroundWindow() == g_allowed_hwnd;
    if (!g_allowed_title.empty()) return wcsstr(title, g_allowed_title.c_str()) != nullptr;
    return wcscmp(title, L"XiaozhuImeCheck") == 0;
}

bool TypeAscii(const std::string& text) {
    for (unsigned char ch : text) {
        if (!OwnForeground()) {
            wchar_t title[512]{};
            GetWindowTextW(GetForegroundWindow(), title, 512);
            Log(std::string("abort_not_foreground=") + Utf8(title));
            return false;
        }
        SHORT scan = VkKeyScanA(static_cast<char>(ch));
        WORD vk = LOBYTE(scan);
        WORD mods = HIBYTE(scan);
        if (mods & 1) keybd_event(VK_SHIFT, 0, 0, 0);
        Tap(vk);
        if (mods & 1) keybd_event(VK_SHIFT, 0, KEYEVENTF_KEYUP, 0);
        Wait(30);
    }
    return true;
}

struct WindowInfo {
    HWND hwnd = nullptr;
    RECT rect{};
    std::wstring cls;
    std::wstring title;
};

BOOL CALLBACK CollectWindow(HWND hwnd, LPARAM param) {
    auto* windows = reinterpret_cast<std::vector<WindowInfo>*>(param);
    if (!IsWindowVisible(hwnd)) return TRUE;
    RECT rect{};
    GetWindowRect(hwnd, &rect);
    if ((rect.right - rect.left) < 2 || (rect.bottom - rect.top) < 2) return TRUE;
    wchar_t cls[128]{};
    wchar_t title[256]{};
    GetClassNameW(hwnd, cls, 128);
    GetWindowTextW(hwnd, title, 256);
    windows->push_back({hwnd, rect, cls, title});
    return TRUE;
}

std::vector<WindowInfo> VisibleWindows() {
    std::vector<WindowInfo> windows;
    EnumWindows(CollectWindow, reinterpret_cast<LPARAM>(&windows));
    return windows;
}

std::string WindowClass(HWND hwnd) {
    if (!hwnd) return std::string("none");
    wchar_t cls[128]{};
    GetClassNameW(hwnd, cls, 128);
    return Utf8(std::wstring(cls));
}

DWORD ServerPid() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    DWORD pid = 0;
    if (Process32FirstW(snap, &entry)) {
        do {
            if (_wcsicmp(entry.szExeFile, L"WeaselServer.exe") == 0) {
                pid = entry.th32ProcessID;
                break;
            }
        } while (Process32NextW(snap, &entry));
    }
    CloseHandle(snap);
    return pid;
}

void LogModules(DWORD pid, const char* label) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) {
        Log(std::string(label) + " modules_unavailable");
        return;
    }
    MODULEENTRY32W module{};
    module.dwSize = sizeof(module);
    if (Module32FirstW(snap, &module)) {
        do {
            std::wstring path = module.szExePath;
            std::wstring lower = path;
            for (wchar_t& ch : lower) ch = static_cast<wchar_t>(towlower(ch));
            if (lower.find(L"weasel") != std::wstring::npos || lower.find(L"rime") != std::wstring::npos ||
                lower.find(L"focus_tsf") != std::wstring::npos || lower.find(L"msctf") != std::wstring::npos) {
                Log(std::string(label) + " " + Utf8(path));
            }
        } while (Module32NextW(snap, &module));
    }
    CloseHandle(snap);
}

void LogServerPath() {
    DWORD pid = ServerPid();
    Log("server_pid=" + std::to_string(pid));
    if (!pid) return;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return;
    wchar_t path[MAX_PATH]{};
    DWORD size = MAX_PATH;
    if (QueryFullProcessImageNameW(process, 0, path, &size)) Log(std::string("server_path=") + Utf8(path));
    CloseHandle(process);
    LogModules(pid, "server_module");
}

bool SaveBmp(const RECT& rect, const std::wstring& path) {
    int width = rect.right - rect.left;
    int height = rect.bottom - rect.top;
    if (width <= 0 || height <= 0) return false;
    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, width, height);
    HGDIOBJ old = SelectObject(memory, bitmap);
    BitBlt(memory, 0, 0, width, height, screen, rect.left, rect.top, SRCCOPY);
    BITMAPINFOHEADER header{};
    header.biSize = sizeof(header);
    header.biWidth = width;
    header.biHeight = height;
    header.biPlanes = 1;
    header.biBitCount = 32;
    header.biCompression = BI_RGB;
    std::vector<unsigned char> pixels(static_cast<size_t>(width) * height * 4);
    GetDIBits(memory, bitmap, 0, height, pixels.data(), reinterpret_cast<BITMAPINFO*>(&header), DIB_RGB_COLORS);
    BITMAPFILEHEADER file{};
    file.bfType = 0x4D42;
    file.bfOffBits = sizeof(file) + sizeof(header);
    file.bfSize = file.bfOffBits + static_cast<DWORD>(pixels.size());
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<char*>(&file), sizeof(file));
    out.write(reinterpret_cast<char*>(&header), sizeof(header));
    out.write(reinterpret_cast<char*>(pixels.data()), pixels.size());
    SelectObject(memory, old);
    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return static_cast<bool>(out);
}

// [重要] 候选面板由 TSF 客户端 DLL 在**本进程内**自绘（WeaselTSF/CCandidateList
// 里 make_unique<UI>()），不是 WeaselServer 画的。因此不能靠「新出现的窗口」diff
// 去找它：面板展开会重建窗口，Windows 可能复用同一个 HWND，旧 diff 逻辑会把复用
// 的 HWND 当成"已存在"而漏掉面板，导致 grid_expanded 永远为 0（上一轮验收即此坑）。
// 改为：按 本进程 + 类名 ATL: + 尺寸 直接定位，与窗口是否"新出现"无关。
HWND FindOwnPanel(bool allow_tall) {
    HWND best = nullptr;
    int best_area = 0;
    DWORD self = GetCurrentProcessId();
    for (const WindowInfo& window : VisibleWindows()) {
        if (window.hwnd == g_main) continue;
        DWORD owner = 0;
        GetWindowThreadProcessId(window.hwnd, &owner);
        if (owner != self) continue;
        if (window.cls.rfind(L"ATL:", 0) != 0) continue;
        int width = window.rect.right - window.rect.left;
        int height = window.rect.bottom - window.rect.top;
        if (width < 80 || height < 20) continue;
        if (!allow_tall && height > 300) continue;
        if (height > 900) continue;
        int area = width * height;
        if (area > best_area) {
            best = window.hwnd;
            best_area = area;
        }
    }
    return best;
}

HWND CandidateWindow(const std::vector<WindowInfo>& before) {
    (void)before;
    HWND found = FindOwnPanel(false);
    if (found) {
        RECT r{};
        GetWindowRect(found, &r);
        Log("candidate_window class=" + WindowClass(found) + " rect=" + std::to_string(r.left) + "," +
            std::to_string(r.top) + "," + std::to_string(r.right) + "," + std::to_string(r.bottom));
    }
    return found;
}

void ForceForeground(HWND hwnd) {
    HWND current = GetForegroundWindow();
    DWORD from = GetWindowThreadProcessId(current, nullptr);
    DWORD mine = GetCurrentThreadId();
    AttachThreadInput(mine, from, TRUE);
    ShowWindow(hwnd, SW_SHOW);
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    SetForegroundWindow(hwnd);
    SetFocus(g_edit);
    SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    AttachThreadInput(mine, from, FALSE);
    Wait(150);
    wchar_t title[256]{};
    GetWindowTextW(GetForegroundWindow(), title, 256);
    Log(std::string("foreground=") + Utf8(title));
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

bool ActivateWeasel() {
    ITfInputProcessorProfileMgr* manager = nullptr;
    HRESULT created = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                                       __uuidof(ITfInputProcessorProfileMgr), reinterpret_cast<void**>(&manager));
    if (FAILED(created) || !manager) {
        Log("activate_hr=" + std::to_string(static_cast<unsigned long>(created)));
        return false;
    }
    HRESULT activated = manager->ActivateProfile(TF_PROFILETYPE_INPUTPROCESSOR, 0x0804, kWeasel, kProfile, nullptr,
                                                 TF_IPPMF_FORPROCESS | TF_IPPMF_ENABLEPROFILE |
                                                     TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE);
    TF_INPUTPROCESSORPROFILE profile{};
    HRESULT current = manager->GetActiveProfile(GUID_TFCAT_TIP_KEYBOARD, &profile);
    wchar_t clsid[80]{};
    StringFromGUID2(profile.clsid, clsid, 80);
    Log("activate_hr=" + std::to_string(static_cast<unsigned long>(activated)) +
        " active_hr=" + std::to_string(static_cast<unsigned long>(current)) +
        " profile_type=" + std::to_string(profile.dwProfileType) + " clsid=" + Utf8(clsid));
    manager->Release();
    return SUCCEEDED(activated);
}

bool Composing() {
    HIMC context = ImmGetContext(g_edit);
    if (!context) return false;
    LONG bytes = ImmGetCompositionStringW(context, GCS_COMPSTR, nullptr, 0);
    ImmReleaseContext(g_edit, context);
    return bytes > 0;
}

HWND FindOwnPanel(bool allow_tall);

// 判断是否处于中文组字态。
// 注意：小住用 inline preedit，组字串直接落在应用编辑框里，TSF 的
// GCS_COMPSTR 是空的，所以 Composing() 恒为 false，不能作为判据。
// 可靠判据只有一个：按键后**是否真的出现候选**（面板或 ITfCandidateListUIElement）。
void EnsureChinese(const std::vector<WindowInfo>&) {
    ForceForeground(g_main);
    SetFocus(g_edit);
    ClearText();
    bool chinese = false;
    for (int attempt = 0; attempt < 2 && !chinese; ++attempt) {
        ClearText();
        double t0 = NowMs();
        TypeAscii("nihao");
        HWND panel = nullptr;
        for (int i = 0; i < 12; ++i) {
            Wait(110);
            panel = FindOwnPanel(false);
            if (panel || HasCandidates()) break;
        }
        chinese = (panel != nullptr) || HasCandidates();
        Log(std::string("ime_mode_chinese=") + (chinese ? "1" : "0") +
            " compose_ms=" + std::to_string(NowMs() - t0) +
            " text=" + Utf8(ReadText()));
        if (chinese) break;
        // 只有确认不在中文态时才切一次，避免把中文态误切到英文。
        Tap(VK_ESCAPE);
        Wait(80);
        ClearText();
        Tap(VK_SHIFT);
        Wait(260);
    }
    Tap(VK_ESCAPE);
    Wait(80);
    ClearText();
    Log(std::string("first_compose_ms=") + std::to_string(0));
}

double Percentile(std::vector<double> values, double ratio) {
    if (values.empty()) return -1;
    std::sort(values.begin(), values.end());
    size_t index = static_cast<size_t>(std::ceil(ratio * values.size())) - 1;
    if (index >= values.size()) index = values.size() - 1;
    return values[index];
}

void Setup(const std::wstring& log_path) {
    g_log.open(log_path, std::ios::app);
    g_caps = (GetKeyState(VK_CAPITAL) & 1) != 0;
    if (g_caps) Tap(VK_CAPITAL);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    WNDCLASSW cls{};
    cls.lpfnWndProc = WindowProc;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"XiaozhuImeCheck";
    cls.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    RegisterClassW(&cls);
    g_main = CreateWindowExW(WS_EX_APPWINDOW, cls.lpszClassName, L"XiaozhuImeCheck",
                             WS_OVERLAPPEDWINDOW | WS_VISIBLE, 120, 120, 640, 220, nullptr, nullptr, cls.hInstance,
                             nullptr);
    HWND hwnd = g_main;
    g_edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
                             8, 8, 600, 160, hwnd, nullptr, cls.hInstance, nullptr);
    SendMessageW(g_edit, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
    ForceForeground(hwnd);
    LogServerPath();
    LogModules(GetCurrentProcessId(), "client_module");
    ActivateWeasel();
    Wait(200);
    EnsureChinese(VisibleWindows());
}

std::wstring CommitKeys(const std::string& letters, WORD finish) {
    ForceForeground(g_main);
    SetFocus(g_edit);
    wchar_t focus_class[64]{};
    GetClassNameW(GetFocus(), focus_class, 64);
    Log(std::string("focus=") + Utf8(focus_class));
    ClearText();
    std::wstring before = ReadText();
    TypeAscii(letters);
    Wait(120);
    Log("preedit=" + Utf8(ReadComposition().empty() ? ReadText() : ReadComposition()));
    Tap(finish);
    DWORD end = GetTickCount() + 1500;
    std::wstring text = ReadText();
    while (GetTickCount() < end) {
        Pump();
        text = ReadText();
        if (text != before && !text.empty()) break;
        Sleep(15);
    }
    Wait(150);
    return ReadText();
}

void RunEnter() {
    ForceForeground(g_main);
    LogModules(GetCurrentProcessId(), "client_before_key");
    Log(std::string("result=") + Utf8(CommitKeys("nihao", VK_RETURN)));
    LogModules(GetCurrentProcessId(), "client_after_key");
}
void RunSpace() { Log(std::string("result=") + Utf8(CommitKeys("nihao", VK_SPACE))); }
void RunDigit() { Log(std::string("result=") + Utf8(CommitKeys("nihao", static_cast<WORD>('2')))); }
void RunEsc() {
    ClearText();
    TypeAscii("nihao");
    Wait(120);
    Log("preedit=" + Utf8(ReadComposition().empty() ? ReadText() : ReadComposition()));
    Tap(VK_ESCAPE);
    Wait(200);
    Log(std::string("result=") + Utf8(ReadText()));
}
void RunEmptyEnter() {
    ClearText();
    Tap(VK_RETURN);
    Wait(200);
    std::wstring text = ReadText();
    Log("result_len=" + std::to_string(text.size()));
    Log(std::string("has_newline=") + (text.find(L'\r') != std::wstring::npos || text.find(L'\n') != std::wstring::npos ? "1" : "0"));
}
void RunEmptyDot() {
    ClearText();
    Tap(VK_OEM_PERIOD);
    Wait(250);
    Log(std::string("result=") + Utf8(ReadText()));
}
void RunComma() {
    ClearText();
    Tap(VK_OEM_COMMA);
    Wait(250);
    Log(std::string("empty_comma=") + Utf8(ReadText()));
    ClearText();
    TypeAscii("nihao");
    Tap(VK_SPACE);
    Wait(200);
    Tap(VK_OEM_COMMA);
    Wait(250);
    Log(std::string("after_word_comma=") + Utf8(ReadText()));
}

void RunUrl() {
    const char* urls[] = {"xiaomi.com", "xiaomi.cn/1", "www.baidu.com", "chat.openai.com",
                          "github.com/rime/weasel", "example.com/a?b=1&c=2"};
    for (const char* url : urls) {
        ClearText();
        std::string sofar;
        int display_ok = 1;
        for (const unsigned char* cursor = reinterpret_cast<const unsigned char*>(url); *cursor; ++cursor) {
            sofar.push_back(static_cast<char>(*cursor));
            SHORT scan = VkKeyScanA(static_cast<char>(*cursor));
            WORD vk = LOBYTE(scan);
            WORD mods = HIBYTE(scan);
            if (mods & 1) keybd_event(VK_SHIFT, 0, 0, 0);
            Tap(vk);
            if (mods & 1) keybd_event(VK_SHIFT, 0, KEYEVENTF_KEYUP, 0);
            Wait(40);
            std::wstring composed = ReadComposition();
            std::string shown = Utf8(composed.empty() ? ReadText() : composed);
            bool raw = sofar.find('.') != std::string::npos;
            if (raw && shown != sofar) display_ok = 0;
            Log("step target=" + std::string(url) + " sofar=" + sofar + " shown=" + shown);
        }
        Tap(VK_RETURN);
        Wait(250);
        std::string committed = Utf8(ReadText());
        Log("url target=" + std::string(url) + " commit=" + committed + " display_ok=" + std::to_string(display_ok) +
            " commit_ok=" + std::to_string(committed == url ? 1 : 0));
    }
}

void RunBackspace() {
    ClearText();
    TypeAscii("xiaomi.com");
    Wait(80);
    for (int i = 0; i < 4; ++i) {
        Tap(VK_BACK);
        Wait(40);
    }
    Log("preedit=" + Utf8(ReadComposition().empty() ? ReadText() : ReadComposition()));
    auto before = VisibleWindows();
    Wait(120);
    HWND cand = CandidateWindow(before);
    Log(std::string("candidate_after_backspace=") + (cand ? "1" : "0"));
}

void ShotCandidate(const std::wstring& path, const std::string& keys, bool page_down) {
    auto before = VisibleWindows();
    TypeAscii(keys.c_str());
    Wait(200);
    if (page_down) {
        Tap(VK_NEXT);
        Wait(250);
    }
    Wait(400);
    DWORD pid = ServerPid();
    for (const WindowInfo& window : VisibleWindows()) {
        bool existed = false;
        for (const WindowInfo& old : before) {
            if (old.hwnd == window.hwnd) existed = true;
        }
        if (existed) continue;
        DWORD owner = 0;
        GetWindowThreadProcessId(window.hwnd, &owner);
        Log("new_window pid=" + std::to_string(owner) + " server=" + std::to_string(owner == pid ? 1 : 0) +
            " class=" + Utf8(window.cls) + " title=" + Utf8(window.title) + " rect=" +
            std::to_string(window.rect.left) + "," + std::to_string(window.rect.top) + "," +
            std::to_string(window.rect.right) + "," + std::to_string(window.rect.bottom));
    }
    const wchar_t* names[] = {L"WeaselPanel", L"WeaselUI", L"CandidateWindow", L"SoIMEUI"};
    for (const wchar_t* name : names) {
        HWND found = FindWindowW(name, nullptr);
        Log(std::string("find ") + Utf8(name) + "=" + std::to_string(reinterpret_cast<uintptr_t>(found)));
    }
    HWND cand = CandidateWindow(before);
    if (!cand) {
        Log("shot_missing=1");
        return;
    }
    RECT rect{};
    GetWindowRect(cand, &rect);
    Log(std::string("shot_saved=") + (SaveBmp(rect, path) ? "1" : "0") + " path=" + Utf8(path));
}

void RunClick(const std::wstring& shot) {
    auto before = VisibleWindows();
    TypeAscii("nihao");
    Wait(300);
    HWND cand = CandidateWindow(before);
    if (!cand) {
        Log("click_missing=1");
        return;
    }
    RECT rect{};
    GetWindowRect(cand, &rect);
    SaveBmp(rect, shot);
    int width = rect.right - rect.left;
    int height = rect.bottom - rect.top;
    int x = rect.left + width * 3 / 10;
    int y = rect.top + height / 2;
    Log("click_at=" + std::to_string(x) + "," + std::to_string(y));
    SetCursorPos(x, y);
    Wait(50);
    INPUT input[2]{};
    input[0].type = INPUT_MOUSE;
    input[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    input[1].type = INPUT_MOUSE;
    input[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(2, input, sizeof(INPUT));
    Wait(400);
    Log(std::string("result=") + Utf8(ReadText()));
}

void RunPage(bool up) {
    ForceForeground(g_main);
    SetFocus(g_edit);
    ClearText();
    TypeAscii("yi");
    Wait(350);
    Tap(VK_NEXT);
    Wait(350);
    if (up) {
        Tap(VK_PRIOR);
        Wait(350);
    }
    Tap(static_cast<WORD>('1'));
    Wait(300);
    Log(std::string("result=") + Utf8(ReadText()));
}

void RunWheel(const std::wstring& shot) {
    auto before = VisibleWindows();
    TypeAscii("yi");
    Wait(250);
    HWND cand = CandidateWindow(before);
    if (!cand) {
        Log("wheel_missing=1");
        return;
    }
    RECT rect{};
    GetWindowRect(cand, &rect);
    int x = (rect.left + rect.right) / 2;
    int y = (rect.top + rect.bottom) / 2;
    SetCursorPos(x, y);
    Wait(40);
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = MOUSEEVENTF_WHEEL;
    input.mi.mouseData = static_cast<DWORD>(-WHEEL_DELTA);
    SendInput(1, &input, sizeof(INPUT));
    Wait(250);
    SaveBmp(rect, shot);
    Tap(static_cast<WORD>('1'));
    Wait(300);
    Log(std::string("result=") + Utf8(ReadText()));
}

void RunPerf() {
    ClearText();
    double start = NowMs();
    Tap(LetterKey(L'n'));
    DWORD end = GetTickCount() + 1500;
    while (GetTickCount() < end && ReadComposition().empty()) {
        Pump();
        Sleep(1);
    }
    Log("first_key_ms=" + std::to_string(NowMs() - start));
    Tap(VK_ESCAPE);
    Wait(100);
    ClearText();
    std::vector<double> samples;
    for (int i = 0; i < 40; ++i) {
        std::wstring before = ReadComposition();
        double t0 = NowMs();
        Tap(LetterKey(L'a'));
        DWORD limit = GetTickCount() + 400;
        while (GetTickCount() < limit && ReadComposition() == before) {
            Pump();
            Sleep(1);
        }
        samples.push_back(NowMs() - t0);
        Tap(VK_BACK);
        Wait(15);
    }
    Log("hot_key_p95_ms=" + std::to_string(Percentile(samples, 0.95)));
    Log("hot_key_n=" + std::to_string(samples.size()));
    ClearText();
    auto before = VisibleWindows();
    TypeAscii("yi");
    Wait(200);
    HWND cand = CandidateWindow(before);
    std::vector<double> pages;
    if (cand) {
        RECT rect{};
        GetWindowRect(cand, &rect);
        HDC screen = GetDC(nullptr);
        int x = rect.left + (rect.right - rect.left) / 3;
        int y = rect.top + (rect.bottom - rect.top) / 2;
        for (int i = 0; i < 8; ++i) {
            COLORREF samples[3] = {GetPixel(screen, x, y), GetPixel(screen, x + 30, y), GetPixel(screen, x + 60, y)};
            double t0 = NowMs();
            Tap(VK_NEXT);
            DWORD limit = GetTickCount() + 300;
            bool changed = false;
            while (GetTickCount() < limit) {
                Pump();
                if (GetPixel(screen, x, y) != samples[0] || GetPixel(screen, x + 30, y) != samples[1] ||
                    GetPixel(screen, x + 60, y) != samples[2]) {
                    changed = true;
                    break;
                }
                Sleep(1);
            }
            double elapsed = NowMs() - t0;
            if (changed) pages.push_back(elapsed);
            Wait(40);
        }
        ReleaseDC(nullptr, screen);
    }
    Log("page_p95_ms=" + std::to_string(Percentile(pages, 0.95)));
    Log("page_samples=" + std::to_string(pages.size()));
    Tap(VK_ESCAPE);
    Wait(80);
    ClearText();
    double t0 = NowMs();
    TypeAscii("nihao");
    Tap(VK_SPACE);
    Wait(80);
    TypeAscii("shijie");
    Tap(VK_SPACE);
    Wait(200);
    Log("continuous_ms=" + std::to_string(NowMs() - t0));
    Log(std::string("continuous_text=") + Utf8(ReadText()));
}

HWND FindCandidateQuiet(const std::vector<WindowInfo>& before) {
    for (const WindowInfo& window : VisibleWindows()) {
        bool existed = false;
        for (const WindowInfo& old : before) {
            if (old.hwnd == window.hwnd) existed = true;
        }
        if (existed || window.cls.rfind(L"ATL:", 0) != 0) continue;
        int width = window.rect.right - window.rect.left;
        int height = window.rect.bottom - window.rect.top;
        if (width >= 80 && height >= 20 && height <= 240) return window.hwnd;
    }
    return nullptr;
}

struct Frame {
    unsigned hash = 0;
    double capture_ms = 0;
    bool ok = false;
};

Frame CaptureFrame(HWND hwnd) {
    Frame frame;
    if (!IsWindow(hwnd)) return frame;
    RECT rect{};
    if (!GetWindowRect(hwnd, &rect)) return frame;
    int width = rect.right - rect.left;
    int height = rect.bottom - rect.top;
    if (width < 20 || height < 10 || width > 2400 || height > 800) return frame;
    double start = NowMs();
    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, width, height);
    HGDIOBJ old = SelectObject(memory, bitmap);
    BitBlt(memory, 0, 0, width, height, screen, rect.left, rect.top, SRCCOPY);
    BITMAPINFOHEADER header{};
    header.biSize = sizeof(header);
    header.biWidth = width;
    header.biHeight = -height;
    header.biPlanes = 1;
    header.biBitCount = 32;
    header.biCompression = BI_RGB;
    std::vector<unsigned char> pixels(static_cast<size_t>(width) * height * 4);
    GetDIBits(memory, bitmap, 0, height, pixels.data(), reinterpret_cast<BITMAPINFO*>(&header), DIB_RGB_COLORS);
    unsigned hash = 2166136261u;
    for (size_t i = 0; i < pixels.size(); i += 16) {
        hash ^= pixels[i];
        hash *= 16777619u;
    }
    SelectObject(memory, old);
    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    frame.hash = hash;
    frame.capture_ms = NowMs() - start;
    frame.ok = true;
    return frame;
}

// start 由调用方在 SendInput 之前取，避免「SendInput 之后才计时」低估延迟。
bool WaitFrameChange(HWND hwnd, unsigned previous, double start, double* elapsed, double* capture_ms) {
    DWORD limit = GetTickCount() + 250;
    while (GetTickCount() < limit) {
        Pump();
        Frame frame = CaptureFrame(hwnd);
        if (frame.ok && frame.hash != previous) {
            *elapsed = NowMs() - start;
            *capture_ms = frame.capture_ms;
            return true;
        }
    }
    *elapsed = NowMs() - start;
    *capture_ms = 0;
    return false;
}

void LogDistribution(const char* name, std::vector<double> values, int failures) {
    Log(std::string(name) + "_n=" + std::to_string(values.size()));
    Log(std::string(name) + "_fail=" + std::to_string(failures));
    if (values.empty()) return;
    std::sort(values.begin(), values.end());
    Log(std::string(name) + "_p50_ms=" + std::to_string(values[(values.size() - 1) / 2]));
    Log(std::string(name) + "_p95_ms=" + std::to_string(Percentile(values, 0.95)));
    Log(std::string(name) + "_p99_ms=" + std::to_string(Percentile(values, 0.99)));
    Log(std::string(name) + "_max_ms=" + std::to_string(values.back()));
}

void RunBench() {
    auto before = VisibleWindows();
    double first = NowMs();
    Tap(LetterKey(L'n'));
    HWND first_window = nullptr;
    DWORD first_limit = GetTickCount() + 1500;
    while (GetTickCount() < first_limit) {
        Pump();
        first_window = FindCandidateQuiet(before);
        if (first_window) break;
        Sleep(1);
    }
    Log("first_window_ms=" + std::to_string(NowMs() - first));
    Log(std::string("first_window_seen=") + (first_window ? "1" : "0"));
    Tap(VK_ESCAPE);
    Wait(80);
    ClearText();

    before = VisibleWindows();
    TypeAscii("nihao");
    Wait(150);
    HWND cand = FindCandidateQuiet(before);
    Log(std::string("hot_window=") + (cand ? "1" : "0"));
    std::vector<double> keys;
    std::vector<double> captures;
    int key_fail = 0;
    if (cand) {
        bool full = true;
        for (int i = 0; i < 60 && keys.size() < 100; ++i) {
            Frame frame = CaptureFrame(cand);
            double elapsed = 0;
            double capture = 0;
            double t0 = NowMs();
            Tap(VK_BACK);
            bool changed = frame.ok && WaitFrameChange(cand, frame.hash, t0, &elapsed, &capture);
            if (changed) {
                keys.push_back(elapsed);
                captures.push_back(capture);
            } else ++key_fail;
            full = false;
            frame = CaptureFrame(cand);
            t0 = NowMs();
            Tap(LetterKey(L'o'));
            changed = frame.ok && WaitFrameChange(cand, frame.hash, t0, &elapsed, &capture);
            if (changed) {
                keys.push_back(elapsed);
                captures.push_back(capture);
            } else ++key_fail;
            full = true;
            if (!IsWindow(cand)) break;
        }
        Log(std::string("hot_restored=") + (full ? "1" : "0"));
        std::vector<double> idle;
        for (int i = 0; i < 100 && IsWindow(cand); ++i) idle.push_back(CaptureFrame(cand).capture_ms);
        LogDistribution("capture_idle", idle, 0);
    }
    LogDistribution("hot_window", keys, key_fail);
    LogDistribution("capture", captures, 0);

    Tap(VK_ESCAPE);
    Wait(80);
    ClearText();
    before = VisibleWindows();
    TypeAscii("yi");
    Wait(150);
    cand = FindCandidateQuiet(before);
    std::vector<double> pages;
    int page_fail = 0;
    int page_boundary = 0;
    bool forward = true;
    if (cand) {
        for (int i = 0; i < 80 && pages.size() < 50; ++i) {
            Frame frame = CaptureFrame(cand);
            double elapsed = 0;
            double capture = 0;
            double t0 = NowMs();
            Tap(forward ? VK_NEXT : VK_PRIOR);
            bool changed = frame.ok && WaitFrameChange(cand, frame.hash, t0, &elapsed, &capture);
            if (changed) pages.push_back(elapsed);
            else {
                ++page_boundary;
                forward = !forward;
                if (page_boundary > 4 && pages.empty()) {
                    ++page_fail;
                    break;
                }
            }
        }
    } else {
        page_fail = 50;
    }
    Log("page_boundary=" + std::to_string(page_boundary));
    LogDistribution("page_window", pages, page_fail);

    Tap(VK_ESCAPE);
    Wait(60);
    ClearText();
    double sentence = NowMs();
    TypeAscii("jintianxiawuliangdianzaihuochezhanjian");
    Tap(VK_SPACE);
    Wait(40);
    TypeAscii("mian");
    Tap(VK_SPACE);
    Wait(200);
    Log("long_sentence_ms=" + std::to_string(NowMs() - sentence));
    Log(std::string("long_sentence=") + Utf8(ReadText()));
}

void TapShift(WORD key) {
    INPUT input[2]{};
    input[0].type = INPUT_KEYBOARD;
    input[0].ki.wVk = key;
    input[1] = input[0];
    input[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, input, sizeof(INPUT));
    Pump();
}

void RunExtra(const std::wstring& shot) {
    SetWindowPos(g_main, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    ForceForeground(g_main);
    if (!OwnForeground()) {
        Log("extra_aborted=1");
        SetWindowPos(g_main, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        return;
    }
    ClearText();
    TypeAscii("xiaomi.com");
    Wait(80);
    for (int i = 0; i < 4; ++i) {
        Tap(VK_BACK);
        Wait(50);
    }
    Wait(120);
    Log("url_back_preedit=" + Utf8(ReadComposition()));
    HWND cand = nullptr;
    DWORD self = GetCurrentProcessId();
    for (const WindowInfo& window : VisibleWindows()) {
        DWORD owner = 0;
        GetWindowThreadProcessId(window.hwnd, &owner);
        if (owner != self || window.cls.rfind(L"ATL:", 0) != 0) continue;
        int width = window.rect.right - window.rect.left;
        int height = window.rect.bottom - window.rect.top;
        if (width >= 80 && height >= 20 && height <= 240) cand = window.hwnd;
    }
    if (cand) {
        RECT rect{};
        GetWindowRect(cand, &rect);
        SaveBmp(rect, shot);
        Log("url_back_shot=1");
    } else {
        Log("url_back_shot=0");
    }
    Tap(static_cast<WORD>('1'));
    Wait(250);
    Log(std::string("url_back_commit=") + Utf8(ReadText()));

    ClearText();
    TapShift(VK_LSHIFT);
    Wait(120);
    Tap(LetterKey(L'n'));
    Wait(200);
    Log(std::string("left_shift_composing=") + (Composing() ? "1" : "0") + " text=" + Utf8(ReadText()));
    Tap(VK_ESCAPE);
    Wait(40);
    ClearText();
    TapShift(VK_LSHIFT);
    Wait(120);

    TapShift(VK_RSHIFT);
    Wait(120);
    Tap(LetterKey(L'n'));
    Wait(200);
    Log(std::string("right_shift_composing=") + (Composing() ? "1" : "0") + " text=" + Utf8(ReadText()));
    Tap(VK_ESCAPE);
    Wait(40);
    ClearText();
    TapShift(VK_RSHIFT);
    Wait(120);

    TypeAscii("nihao");
    Tap(VK_SPACE);
    Wait(80);
    SHORT quote = VkKeyScanA('"');
    if (HIBYTE(quote) & 1) keybd_event(VK_SHIFT, 0, 0, 0);
    Tap(LOBYTE(quote));
    if (HIBYTE(quote) & 1) keybd_event(VK_SHIFT, 0, KEYEVENTF_KEYUP, 0);
    Wait(80);
    if (HIBYTE(quote) & 1) keybd_event(VK_SHIFT, 0, 0, 0);
    Tap(LOBYTE(quote));
    if (HIBYTE(quote) & 1) keybd_event(VK_SHIFT, 0, KEYEVENTF_KEYUP, 0);
    Wait(150);
    Log(std::string("paired_quote=") + Utf8(ReadText()));
    ClearText();

    ForceForeground(g_main);
    SetFocus(g_edit);
    TypeAscii("zhongguo");
    Wait(80);
    Log("mid_before=" + Utf8(ReadComposition()));
    Tap(VK_LEFT);
    Wait(60);
    Log("mid_left=" + Utf8(ReadComposition()));
    Tap(VK_BACK);
    Wait(60);
    Log("mid_back=" + Utf8(ReadComposition()));
    Tap(LetterKey(L'x'));
    Wait(120);
    Log("mid_pinyin=" + Utf8(ReadComposition()));
    Tap(VK_ESCAPE);
    Wait(40);
    ClearText();

    HWND password = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_PASSWORD | ES_AUTOHSCROLL, 20, 20, 200, 24,
                                    g_main, nullptr, nullptr, nullptr);
    SetFocus(password);
    Wait(80);
    TypeAscii("ab12");
    Wait(150);
    wchar_t hidden[32]{};
    GetWindowTextW(password, hidden, 32);
    Log(std::string("password_text=") + Utf8(hidden));
    Log(std::string("password_composing=") + (Composing() ? "1" : "0"));
    DestroyWindow(password);
    SetFocus(g_edit);
    SetWindowPos(g_main, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
}
}  // namespace

void RunApp(const std::wstring& title_part, const std::wstring& shot) {
    HWND target = nullptr;
    int matches = 0;
    std::wstring seen;
    for (const WindowInfo& window : VisibleWindows()) {
        if (window.title.find(title_part) == std::wstring::npos) continue;
        ++matches;
        target = window.hwnd;
        seen += window.title + L" | ";
    }
    Log("app_matches=" + std::to_string(matches) + " titles=" + Utf8(seen));
    if (matches != 1) {
        bool same = matches > 1;
        std::wstring first;
        for (const WindowInfo& window : VisibleWindows()) {
            if (window.title.find(title_part) == std::wstring::npos) continue;
            if (first.empty()) first = window.title;
            else if (window.title != first) same = false;
        }
        if (!same) return;
        Log("app_same_title=1");
    }
    ForceForeground(target);
    if (GetForegroundWindow() != target) {
        Log("app_aborted=1");
        return;
    }
    g_allowed_title = title_part;
    g_allowed_hwnd = target;
    ShowWindow(g_main, SW_HIDE);
    auto before = VisibleWindows();
    if (!TypeAscii("nihao")) {
        Log("app_aborted=1");
        ShowWindow(g_main, SW_SHOW);
        return;
    }
    HWND focus = GetFocus();
    HIMC context = focus ? ImmGetContext(focus) : nullptr;
    std::wstring composed;
    if (context) {
        LONG bytes = ImmGetCompositionStringW(context, GCS_COMPSTR, nullptr, 0);
        if (bytes > 0) {
            composed.resize(bytes / sizeof(wchar_t));
            ImmGetCompositionStringW(context, GCS_COMPSTR, &composed[0], bytes);
        }
        ImmReleaseContext(focus, context);
    }
    Log("app_preedit=" + Utf8(composed));
    HWND cand = FindCandidateQuiet(before);
    if (cand) {
        RECT rect{};
        GetWindowRect(cand, &rect);
        Log(std::string("app_shot=") + (SaveBmp(rect, shot) ? "1" : "0"));
    } else {
        Log("app_shot=0");
    }
    Tap(VK_SPACE);
    Wait(250);
    wchar_t child_text[512]{};
    HWND child = GetFocus();
    if (child) GetWindowTextW(child, child_text, 512);
    wchar_t edit_text[512]{};
    HWND edit = FindWindowExW(target, nullptr, L"Edit", nullptr);
    if (edit) GetWindowTextW(edit, edit_text, 512);
    Log(std::string("app_focus_text=") + Utf8(child_text));
    Log(std::string("app_edit_text=") + Utf8(edit_text));
    ShowWindow(g_main, SW_SHOW);
}

// ---------------------------------------------------------------------------
// 多排（4 行 x 9 列）真实交互测试。
//
// 设计要点：Weasel 的候选面板是自绘窗口，Windows 不提供读取其文字的标准接口
// （ImmGetCandidateList 只覆盖 IMM 候选列表，TSF 自绘面板没有子控件、没有 UIA 文本）。
// 因此「当前活动行第 N 项的显示文字」只能通过「提交它」来读取：
//   * space  = 提交当前高亮项  -> 得到高亮项文字（视觉上的活动项）
//   * digit:N= 按活动行的数字选词 -> 得到数字选词结果
// 两者相等，才证明「屏幕上高亮的那一项」就是「数字键实际选中的那一项」，
// 也才能排除「视觉编号 vs 引擎索引错位」这类错选。
// 同时用候选窗口高度变化确认「展开成功」，用 rows_est 记录实际行数。
// ---------------------------------------------------------------------------
void MouseClickAt(int x, int y) {
    SetCursorPos(x, y);
    Wait(60);
    INPUT input[2]{};
    input[0].type = INPUT_MOUSE;
    input[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    input[1].type = INPUT_MOUSE;
    input[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(2, input, sizeof(INPUT));
}

// 候选面板查找：展开后高度远大于单排，必须允许高窗口。
HWND FindPanel(const std::vector<WindowInfo>& before, bool allow_tall) {
    (void)before;  // 保留形参仅为兼容调用点；定位逻辑见 FindOwnPanel 的说明。
    return FindOwnPanel(allow_tall);
}

// ---------------------------------------------------------------------------
// 真实候选列表读取（无副作用）。
// Weasel 的候选面板是自绘窗口，但它的 TSF 组件实现了 ITfCandidateListUIElement
// 并通过 ITfUIElementMgr 注册，因此客户端可以读到「屏幕上真实显示的候选文字」
// 以及「当前高亮索引」，而且是纯读取、不会提交、不会改变用户词典顺序。
// 这是「记录当前活动行第 N 项文字」的可靠来源，比用空格提交反推更准确。
// ---------------------------------------------------------------------------
struct CandList {
    bool ok = false;
    UINT count = 0;
    UINT selection = 0;
    std::vector<std::wstring> items;
};

CandList ReadCandList() {
    CandList out;
    ITfThreadMgr* thread_mgr = nullptr;
    if (FAILED(CoCreateInstance(CLSID_TF_ThreadMgr, nullptr, CLSCTX_INPROC_SERVER, IID_ITfThreadMgr,
                                reinterpret_cast<void**>(&thread_mgr))) ||
        !thread_mgr) {
        return out;
    }
    ITfUIElementMgr* element_mgr = nullptr;
    if (FAILED(thread_mgr->QueryInterface(IID_ITfUIElementMgr, reinterpret_cast<void**>(&element_mgr))) ||
        !element_mgr) {
        thread_mgr->Release();
        return out;
    }
    UINT best_count = 0;
    for (DWORD id = 0; id < 64; ++id) {
        ITfUIElement* element = nullptr;
        if (element_mgr->GetUIElement(id, &element) != S_OK || !element) continue;
        ITfCandidateListUIElement* list = nullptr;
        if (SUCCEEDED(element->QueryInterface(IID_ITfCandidateListUIElement, reinterpret_cast<void**>(&list))) &&
            list) {
            UINT count = 0;
            if (SUCCEEDED(list->GetCount(&count)) && count >= 2 && count > best_count) {
                BOOL shown = FALSE;
                element->IsShown(&shown);
                std::vector<std::wstring> items;
                items.reserve(count);
                for (UINT i = 0; i < count; ++i) {
                    BSTR text = nullptr;
                    if (SUCCEEDED(list->GetString(i, &text)) && text) {
                        items.push_back(std::wstring(text, SysStringLen(text)));
                        SysFreeString(text);
                    } else {
                        items.push_back(std::wstring());
                    }
                }
                UINT selection = 0;
                list->GetSelection(&selection);
                out.ok = true;
                out.count = count;
                out.selection = selection;
                out.items.swap(items);
                best_count = count;
                Log("cand_shown=" + std::to_string(shown ? 1 : 0) + " cand_id=" + std::to_string(id));
            }
            list->Release();
        }
        element->Release();
    }
    element_mgr->Release();
    thread_mgr->Release();
    return out;
}

// 用 ITfCandidateListUIElement 判断当前是否真的有候选（中文组字态的可靠判据）。
bool HasCandidates() {
    return ReadCandList().ok;
}

// 执行单个多排动作（不含提交参数化，提交动作也走这里）。
void ExecuteGridStep(const std::string& step, HWND panel, RECT& grid, int single_w, int row_h,
                     const std::wstring& base) {
    if (step == "space") {
        Tap(VK_SPACE);
        Wait(420);
    } else if (step == "page" || step == "next") {
        Tap(VK_NEXT);
        Wait(420);
    } else if (step == "pageup" || step == "prior") {
        Tap(VK_PRIOR);
        Wait(420);
    } else if (step == "down") {
        Tap(VK_DOWN);
        Wait(200);
    } else if (step == "right") {
        Tap(VK_RIGHT);
        Wait(160);
    } else if (step.rfind("right:", 0) == 0) {
        int n = atoi(step.c_str() + 6);
        for (int i = 0; i < n; ++i) {
            Tap(VK_RIGHT);
            Wait(150);
        }
    } else if (step == "left") {
        Tap(VK_LEFT);
        Wait(160);
    } else if (step.rfind("left:", 0) == 0) {
        int n = atoi(step.c_str() + 5);
        for (int i = 0; i < n; ++i) {
            Tap(VK_LEFT);
            Wait(150);
        }
    } else if (step.rfind("digit:", 0) == 0) {
        int d = atoi(step.c_str() + 6);
        if (d < 1 || d > 9) {
            Log("bad_digit=" + std::to_string(d));
            return;
        }
        Tap(static_cast<WORD>('0' + d));
        Wait(420);
    } else if (step.rfind("click:", 0) == 0) {
        int target_row = atoi(step.c_str() + 6);
        if (target_row < 1) target_row = 1;
        int cell = single_w / 9;
        int x = grid.left + cell / 2;
        int y = grid.top + (target_row - 1) * row_h + row_h / 2;
        Log("click_at=" + std::to_string(x) + "," + std::to_string(y) + " cell_w=" + std::to_string(cell));
        SaveBmp(grid, base + L"-beforeclick.bmp");
        MouseClickAt(x, y);
        Wait(460);
    } else if (step.rfind("wheel:", 0) == 0) {
        int n = atoi(step.c_str() + 6);
        int cx = (grid.left + grid.right) / 2;
        int cy = (grid.top + grid.bottom) / 2;
        SetCursorPos(cx, cy);
        Wait(60);
        for (int i = 0; i < n; ++i) {
            INPUT input{};
            input.type = INPUT_MOUSE;
            input.mi.dwFlags = MOUSEEVENTF_WHEEL;
            input.mi.mouseData = static_cast<DWORD>(-WHEEL_DELTA);
            SendInput(1, &input, sizeof(INPUT));
            Wait(200);
        }
        if (panel) GetWindowRect(panel, &grid);
        SaveBmp(grid, base + L"-wheel.bmp");
    } else {
        Log("unknown_step=" + step);
    }
}

// grid <log> <拼音> <目标行> <动作序列> <截图基路径>
int RunGrid(const std::string& letters, int row, const std::string& action, const std::wstring& base) {
    ForceForeground(g_main);
    SetFocus(g_edit);
    ClearText();
    auto before = VisibleWindows();
    TypeAscii(letters);
    Wait(340);

    HWND cand = nullptr;
    for (int attempt = 0; attempt < 12 && !cand; ++attempt) {
        Wait(100);
        cand = FindPanel(before, false);
    }
    if (!cand) {
        Log("grid_missing=1");
        Log("result=");
        Tap(VK_ESCAPE);
        return 4;
    }
    RECT single{};
    GetWindowRect(cand, &single);
    int single_h = single.bottom - single.top;
    int single_w = single.right - single.left;
    Log("single_rect=" + std::to_string(single.left) + "," + std::to_string(single.top) + "," +
        std::to_string(single.right) + "," + std::to_string(single.bottom));
    Log("single_h=" + std::to_string(single_h));
    SaveBmp(single, base + L"-single.bmp");

    // 首次 ↓ 由小住 Lua 处理器展开（C++ 补丁随后接管跨行移动）。
    Tap(VK_DOWN);

    // 面板重排是异步的：轮询到高度确实变了再判定，避免固定等待造成的假阴性。
    HWND panel = nullptr;
    RECT grid{};
    int grid_h = 0;
    for (int attempt = 0; attempt < 14; ++attempt) {
        Wait(90);
        panel = FindPanel(before, true);
        if (panel) {
            GetWindowRect(panel, &grid);
            grid_h = grid.bottom - grid.top;
            if (grid_h > single_h + 8) break;
        }
    }
    Log("expanded_h=" + std::to_string(grid_h));
    bool expanded = panel && grid_h >= (single_h * 3) / 2 && grid_h > single_h + 8;
    Log(std::string("grid_expanded=") + (expanded ? "1" : "0"));
    if (!expanded) {
        Log("result=");
        Tap(VK_ESCAPE);
        return 5;
    }
    int rows_est = single_h > 0 ? (grid_h + single_h / 2) / single_h : 0;
    Log("rows_est=" + std::to_string(rows_est));
    Log("width_ratio_pct=" + std::to_string(single_w > 0 ? (grid.right - grid.left) * 100 / single_w : 0));

    // 移动到目标行（每 ↓ 一格 = +9 高亮，由 C++ 补丁完成）。
    for (int i = 1; i < row; ++i) {
        Tap(VK_DOWN);
        Wait(170);
    }
    Wait(160);
    GetWindowRect(panel, &grid);
    int row_h = rows_est > 0 ? (grid.bottom - grid.top) / rows_est : (grid.bottom - grid.top) / 4;
    Log("row=" + std::to_string(row));
    Log("row_height=" + std::to_string(row_h));
    SaveBmp(grid, base + L"-row" + std::to_wstring(row) + L".bmp");

    // 拆分动作：末步是「提交」动作（digit/space/click），其余是前置浏览动作。
    std::vector<std::string> steps;
    {
        size_t pos = 0;
        while (pos <= action.size()) {
            size_t sep = action.find('+', pos);
            std::string item = action.substr(pos, sep == std::string::npos ? std::string::npos : sep - pos);
            if (!item.empty()) steps.push_back(item);
            if (sep == std::string::npos) break;
            pos = sep + 1;
        }
    }
    std::string commit_step;
    if (!steps.empty()) {
        const std::string& last = steps.back();
        if (last == "space" || last.rfind("digit:", 0) == 0 || last.rfind("click:", 0) == 0) {
            commit_step = last;
            steps.pop_back();
        }
    }
    for (const std::string& step : steps) {
        Log("prep=" + step);
        ExecuteGridStep(step, panel, grid, single_w, row_h, base);
    }
    if (!steps.empty()) {
        GetWindowRect(panel, &grid);
        SaveBmp(grid, base + L"-prep.bmp");
        Log("row=" + std::to_string(row) + " (after prep)");
    }

    // 关键：在「提交之前」读取真实候选列表，记录活动行每一格的显示文字。
    CandList visible = ReadCandList();
    Log(std::string("cand_ok=") + (visible.ok ? "1" : "0"));
    Log("cand_count=" + std::to_string(visible.count));
    Log("cand_selection=" + std::to_string(visible.selection));
    std::wstring expect;
    std::string expect_src = "none";
    if (visible.ok && !visible.items.empty()) {
        int active_row = static_cast<int>(visible.selection) / 9 + 1;
        Log("active_row=" + std::to_string(active_row));
        Log("highlight=" +
            Utf8(visible.selection < visible.items.size() ? visible.items[visible.selection] : std::wstring()));
        for (size_t i = 0; i < 9; ++i) {
            size_t idx = static_cast<size_t>((active_row - 1) * 9) + i;
            if (idx >= visible.items.size()) break;
            Log("active_item" + std::to_string(i + 1) + "=" + Utf8(visible.items[idx]));
        }
        if (commit_step.rfind("digit:", 0) == 0) {
            int d = atoi(commit_step.c_str() + 6);
            size_t idx = static_cast<size_t>((active_row - 1) * 9) + static_cast<size_t>(d - 1);
            if (idx < visible.items.size()) {
                expect = visible.items[idx];
                expect_src = "digit";
            }
        } else if (commit_step == "space") {
            if (visible.selection < visible.items.size()) {
                expect = visible.items[visible.selection];
                expect_src = "space";
            }
        } else if (commit_step.rfind("click:", 0) == 0) {
            int click_row = atoi(commit_step.c_str() + 6);
            size_t idx = static_cast<size_t>((click_row - 1) * 9);
            if (idx < visible.items.size()) {
                expect = visible.items[idx];
                expect_src = "click";
            }
        }
        std::string dump;
        for (size_t i = 0; i < visible.items.size() && i < 36; ++i) {
            if (!dump.empty()) dump += " ";
            dump += std::to_string(i) + ":" + Utf8(visible.items[i]);
        }
        Log("cand_dump=" + dump);
    }
    // ITfCandidateListUIElement::GetString 返回的候选文字带尾随空格（为了排版留白），
    // 上屏结果不会带。比对前统一裁剪首尾空白，否则永远 match=0。
    expect = TrimWs(expect);
    Log("expect_src=" + expect_src);
    Log("expect=" + Utf8(expect));

    std::wstring result;
    if (!commit_step.empty()) {
        Log("commit=" + commit_step);
        ExecuteGridStep(commit_step, panel, grid, single_w, row_h, base);
        Wait(420);
        result = TrimWs(ReadText());
    }
    Log(std::string("result=") + Utf8(result));
    Log(std::string("result_len=") + std::to_string(result.size()));
    Log(std::string("match=") + (!expect.empty() && result == expect ? "1" : "0"));
    Tap(VK_ESCAPE);
    Wait(120);
    ClearText();
    return 0;
}

// cands <log> <拼音>：只读取并打印真实候选列表（用于验证读取通道本身）。
int RunCandDump(const std::string& letters, int downs) {
    ForceForeground(g_main);
    SetFocus(g_edit);
    ClearText();
    auto before = VisibleWindows();
    TypeAscii(letters);
    Wait(340);
    HWND cand = FindPanel(before, false);
    if (!cand) {
        Log("grid_missing=1");
        return 4;
    }
    RECT single{};
    GetWindowRect(cand, &single);
    Log("single_h=" + std::to_string(single.bottom - single.top));
    Log("single_w=" + std::to_string(single.right - single.left));
    for (int i = 0; i < downs; ++i) {
        Tap(VK_DOWN);
        Wait(320);
    }
    HWND panel = FindPanel(before, true);
    RECT grid{};
    if (panel) GetWindowRect(panel, &grid);
    Log("expanded_h=" + std::to_string(panel ? grid.bottom - grid.top : 0));
    Log("expanded_w=" + std::to_string(panel ? grid.right - grid.left : 0));
    Log(std::string("panel_class=") + (panel ? WindowClass(panel) : std::string("none")));
    if (panel) {
        RECT pr = grid;
        SaveBmp(pr, L"evidence/probe-cands-expanded.bmp");
    }
    CandList visible = ReadCandList();
    Log(std::string("cand_ok=") + (visible.ok ? "1" : "0"));
    Log("cand_count=" + std::to_string(visible.count));
    Log("cand_selection=" + std::to_string(visible.selection));
    std::string dump;
    for (size_t i = 0; i < visible.items.size() && i < 36; ++i) {
        if (!dump.empty()) dump += " ";
        dump += std::to_string(i) + ":" + Utf8(visible.items[i]);
    }
    Log("cand_dump=" + dump);
    Tap(VK_ESCAPE);
    Wait(120);
    ClearText();
    return 0;
}

// 多排性能：首次展开、重复展开、多排翻页。计时起点都在 SendInput 之前。
void RunGridBench() {
    ForceForeground(g_main);
    SetFocus(g_edit);
    ClearText();
    auto before = VisibleWindows();
    TypeAscii("yi");
    Wait(340);
    HWND single = FindPanel(before, false);
    if (!single) {
        Log("grid_bench_no_window=1");
        return;
    }
    RECT r0{};
    GetWindowRect(single, &r0);
    int single_h = r0.bottom - r0.top;
    Log("grid_bench_single_h=" + std::to_string(single_h));

    // 首次展开
    double t0 = NowMs();
    Tap(VK_DOWN);
    HWND panel = nullptr;
    double first_expand = -1;
    DWORD limit = GetTickCount() + 2000;
    while (GetTickCount() < limit) {
        Pump();
        panel = FindPanel(before, true);
        if (panel) {
            RECT r{};
            GetWindowRect(panel, &r);
            if ((r.bottom - r.top) > (single_h * 3) / 2) break;
        }
        Sleep(1);
    }
    if (panel) first_expand = NowMs() - t0;
    bool expanded = false;
    RECT rg{};
    if (panel) {
        GetWindowRect(panel, &rg);
        expanded = (rg.bottom - rg.top) > (single_h * 3) / 2;
    }
    Log("grid_first_expand_ms=" + std::to_string(expanded ? first_expand : -1));
    if (!expanded) {
        Log("grid_bench_expand_failed=1");
        Tap(VK_ESCAPE);
        Wait(100);
        ClearText();
        return;
    }
    int grid_h = rg.bottom - rg.top;
    Log("grid_bench_rows_est=" + std::to_string(single_h > 0 ? (grid_h + single_h / 2) / single_h : 0));

    // 重复展开（↑ 收起 -> ↓ 展开），50 次
    std::vector<double> expands;
    int expand_fail = 0;
    for (int i = 0; i < 70 && expands.size() < 50; ++i) {
        Tap(VK_UP);   // 首行 ↑ => 收起
        Wait(180);
        RECT folded{};
        GetWindowRect(panel, &folded);
        int folded_h = folded.bottom - folded.top;
        double t = NowMs();
        Tap(VK_DOWN);
        double took = -1;
        DWORD lim = GetTickCount() + 800;
        while (GetTickCount() < lim) {
            Pump();
            RECT r{};
            if (!GetWindowRect(panel, &r)) break;
            if ((r.bottom - r.top) != folded_h) { took = NowMs() - t; break; }
            Sleep(1);
        }
        if (took >= 0) expands.push_back(took);
        else ++expand_fail;
        if (!IsWindow(panel)) break;
    }
    LogDistribution("grid_expand", expands, expand_fail);
    if (expands.empty()) {
        Log("grid_bench_expand_loop_failed=1");
        Tap(VK_ESCAPE);
        Wait(100);
        ClearText();
        return;
    }

    // 多排翻页（PgDn / PgUp 交替），50 次
    std::vector<double> flips;
    int flip_fail = 0;
    bool forward = true;
    for (int i = 0; i < 80 && flips.size() < 50; ++i) {
        Frame frame = CaptureFrame(panel);
        double elapsed = 0;
        double capture = 0;
        double t = NowMs();
        Tap(forward ? VK_NEXT : VK_PRIOR);
        bool changed = frame.ok && WaitFrameChange(panel, frame.hash, t, &elapsed, &capture);
        if (changed) flips.push_back(elapsed);
        else { ++flip_fail; forward = !forward; }
        if (!IsWindow(panel)) break;
    }
    LogDistribution("grid_page", flips, flip_fail);

    Tap(VK_ESCAPE);
    Wait(100);
    ClearText();
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return 2;
    std::wstring mode = argv[2];
    Setup(argv[1]);
    Log(std::string("mode=") + Utf8(mode));
    if (mode == L"enter") RunEnter();
    else if (mode == L"space") RunSpace();
    else if (mode == L"digit") RunDigit();
    else if (mode == L"commit") {
        // commit <log> <pinyin> <space|enter|digit:N>
        std::string letters = argc > 3 ? Utf8(std::wstring(argv[3])) : "nihao";
        std::string how = argc > 4 ? Utf8(std::wstring(argv[4])) : "space";
        WORD finish = VK_SPACE;
        if (how == "enter") finish = VK_RETURN;
        else if (how.rfind("digit:", 0) == 0) {
            int d = atoi(how.c_str() + 6);
            if (d >= 1 && d <= 9) finish = static_cast<WORD>('0' + d);
        }
        Log(std::string("result=") + Utf8(CommitKeys(letters, finish)));
    }
    else if (mode == L"esc") RunEsc();
    else if (mode == L"emptyenter") RunEmptyEnter();
    else if (mode == L"emptydot") RunEmptyDot();
    else if (mode == L"comma") RunComma();
    else if (mode == L"url") RunUrl();
    else if (mode == L"backspace") RunBackspace();
    else if (mode == L"shot") {
        std::string keys = "nihao";
        if (argc > 4) keys = Utf8(std::wstring(argv[4]));
        bool down = argc > 5 && std::wstring(argv[5]) == L"down";
        ShotCandidate(argc > 3 ? argv[3] : L"candidate.bmp", keys, down);
    }
    else if (mode == L"click") RunClick(argc > 3 ? argv[3] : L"click.bmp");
    else if (mode == L"pagedown") RunPage(false);
    else if (mode == L"pageup") RunPage(true);
    else if (mode == L"wheel") RunWheel(argc > 3 ? argv[3] : L"wheel.bmp");
    else if (mode == L"perf") RunPerf();
    else if (mode == L"bench") RunBench();
    else if (mode == L"extra") RunExtra(argc > 3 ? argv[3] : L"url-back.bmp");
    else if (mode == L"grid") {
        // grid <log> <pinyin> <row> <action> [base]
        std::string letters = argc > 3 ? Utf8(std::wstring(argv[3])) : "yi";
        int row = argc > 4 ? _wtoi(argv[4]) : 1;
        std::string act = argc > 5 ? Utf8(std::wstring(argv[5])) : "space";
        std::wstring base = argc > 6 ? argv[6] : L"grid";
        int rc = RunGrid(letters, row < 1 ? 1 : row, act, base);
        if (g_caps) Tap(VK_CAPITAL);
        CoUninitialize();
        return rc;
    }
    else if (mode == L"gridbench") { RunGridBench(); }
    else if (mode == L"cands") {
        std::string letters = argc > 3 ? Utf8(std::wstring(argv[3])) : "yi";
        int downs = argc > 4 ? _wtoi(argv[4]) : 0;
        int rc = RunCandDump(letters, downs);
        if (g_caps) Tap(VK_CAPITAL);
        CoUninitialize();
        return rc;
    }
    else if (mode == L"app") RunApp(argc > 3 ? argv[3] : L"", argc > 4 ? argv[4] : L"app.bmp");
    else {
        Log("unknown_mode");
        return 3;
    }
    if (g_caps) Tap(VK_CAPITAL);
    CoUninitialize();
    return 0;
}
