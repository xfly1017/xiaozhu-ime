// tsf/FocusProbe.cpp
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include "tsf/FocusProbe.h"

#include <cstdio>
#include <cstring>

#include "tsf/CaretPositioner.h"

namespace focus {
namespace {

// 单文件上限，防止长期运行时把用户磁盘写满。
constexpr unsigned long long kMaxLogBytes = 2ull * 1024ull * 1024ull;

bool ProbeEnabled() {
  wchar_t value[8] = {};
  const DWORD length = ::GetEnvironmentVariableW(L"FOCUS_TSF_PROBE", value, 8);
  if (length == 0 || length >= 8) return true;  // 默认开启
  return !(value[0] == L'0' && value[1] == L'\0');
}

void AppendDir(std::wstring* path, const wchar_t* name) {
  if (path->empty()) return;
  if (!path->empty() && (*path)[path->size() - 1] != L'\\') *path += L'\\';
  *path += name;
  // 目录已存在时 CreateDirectory 返回 ERROR_ALREADY_EXISTS，属正常。
  ::CreateDirectoryW(path->c_str(), nullptr);
}

std::wstring BuildLogPath() {
  wchar_t base[MAX_PATH] = {};
  DWORD length = ::GetEnvironmentVariableW(L"APPDATA", base, MAX_PATH);
  std::wstring dir;
  if (length > 0 && length < MAX_PATH) {
    dir.assign(base, length);
  } else {
    wchar_t temp[MAX_PATH] = {};
    length = ::GetTempPathW(MAX_PATH, temp);
    if (length == 0 || length >= MAX_PATH) return std::wstring();
    dir.assign(temp, length);
  }

  AppendDir(&dir, L"FocusInput");
  AppendDir(&dir, L"log");
  if (dir.empty()) return std::wstring();

  dir += L"\\tsf-";
  dir += std::to_wstring(::GetCurrentProcessId());
  dir += L".log";
  return dir;
}

const std::wstring& CachedLogPath() {
  static const std::wstring path = BuildLogPath();
  return path;
}

}  // namespace

std::wstring ProbeLogPath() { return CachedLogPath(); }

namespace {

// 真正落盘的一行。tail 由调用方拼好（数字或已净化的名字）。
// ProbeLog 与 ProbeHostIdentity 共用它，保证两种记录的时间戳/对齐一致。
void AppendLine(const char* stage, const char* tail) {
  const std::wstring& path = CachedLogPath();
  if (path.empty()) return;

  HANDLE file = ::CreateFileW(path.c_str(), FILE_APPEND_DATA,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return;

  LARGE_INTEGER size = {};
  if (::GetFileSizeEx(file, &size) &&
      static_cast<unsigned long long>(size.QuadPart) > kMaxLogBytes) {
    ::CloseHandle(file);
    return;
  }

  SYSTEMTIME now = {};
  ::GetLocalTime(&now);
  char line[256] = {};
  const int written = sprintf_s(line, "%02u:%02u:%02u.%03u %-24s %s\r\n",
                                now.wHour, now.wMinute, now.wSecond,
                                now.wMilliseconds, stage, tail);
  if (written > 0) {
    DWORD ignored = 0;
    ::WriteFile(file, line, static_cast<DWORD>(written), &ignored, nullptr);
  }
  ::CloseHandle(file);
}

}  // namespace

void ProbeLog(const char* stage, unsigned detail, bool failed) {
  if (stage == nullptr || !ProbeEnabled()) return;
  wchar_t verbose[2] = {};
  const bool include_hot_path =
      ::GetEnvironmentVariableW(L"FOCUS_TSF_PROBE_VERBOSE", verbose, 2) == 1 &&
      verbose[0] == L'1';
  if (!failed && !include_hot_path &&
      (std::strcmp(stage, "composition-set-text") == 0 ||
       std::strcmp(stage, "caret-from-text-ext") == 0 ||
       std::strcmp(stage, "caret-from-hwnd") == 0)) return;
  char tail[48] = {};
  sprintf_s(tail, "0x%08X%s", detail, failed ? " FAIL" : "");
  AppendLine(stage, tail);
}

void ProbeLogWin32(const char* stage, DWORD error) {
  char name[64] = {};
  if (stage != nullptr) {
    sprintf_s(name, "%.54s/w32", stage);
  }
  ProbeLog(name, static_cast<unsigned>(error), error != 0);
}

void ProbeHostIdentity(DWORD pid, const wchar_t* exe_basename) {
  if (!ProbeEnabled() || exe_basename == nullptr) return;
  // 净化：只允许可见 ASCII，且不允许任何路径成分。
  char name[40] = {};
  size_t length = 0;
  for (const wchar_t* p = exe_basename; *p != L'\0'; ++p) {
    if (*p < 0x20 || *p > 0x7E) return;
    if (*p == L'\\' || *p == L'/' || *p == L':') return;
    if (length + 1 >= sizeof(name)) return;
    name[length++] = static_cast<char>(*p);
  }
  if (length == 0) return;
  char tail[80] = {};
  sprintf_s(tail, "pid=%lu name=%s", static_cast<unsigned long>(pid), name);
  AppendLine("host-identity", tail);
}

void RefreshHostIdentityIfChanged() {
  if (!ProbeEnabled()) return;
  // 节流：进程名查询要 OpenProcess + QueryFullProcessImageNameW，不能每键都做。
  constexpr ULONGLONG kThrottleMs = 1500;
  static ULONGLONG last_query_ms = 0;
  static DWORD last_pid = 0;
  const ULONGLONG now = ::GetTickCount64();
  if (last_query_ms != 0 && now - last_query_ms < kThrottleMs) return;
  last_query_ms = now;

  const HWND foreground = ::GetForegroundWindow();
  if (foreground == nullptr) return;
  DWORD pid = 0;
  ::GetWindowThreadProcessId(foreground, &pid);
  if (pid == 0 || pid == last_pid) return;
  last_pid = pid;

  wchar_t path[MAX_PATH] = {};
  DWORD size = MAX_PATH;
  HANDLE process = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  bool ok = false;
  if (process != nullptr) {
    ok = ::QueryFullProcessImageNameW(process, 0, path, &size) != FALSE;
    ::CloseHandle(process);
  }
  if (!ok) {
    // 权限不足（提权进程）时只记 PID：有 PID 就能事后对号入座。
    char tail[40] = {};
    sprintf_s(tail, "pid=%lu name=?", static_cast<unsigned long>(pid));
    AppendLine("host-identity", tail);
    return;
  }
  const wchar_t* base = path;
  for (const wchar_t* p = path; *p != L'\0'; ++p) {
    if (*p == L'\\' || *p == L'/') base = p + 1;
  }
  ProbeHostIdentity(pid, base);
}

void ProbeCaretTally(const CaretTally& tally) {
  if (!ProbeEnabled()) return;
  if (tally.attempts == 0) return;
  // 一行装完一轮区间计数。字段名固定，分析脚本按 key=value 解析，
  // 顺序变了也不影响解析 —— 但请勿重命名，脚本按名字取。
  char tail[320] = {};
  const int written = sprintf_s(
      tail,
      "at=%u ok=%u clip=%u cliprej=%u noctx=%u sessrej=%u noview=%u "
      "nosel=%u nolayout=%u notext=%u empty=%u disc=%u place=%u keep=%u "
      "hide=%u showfail=%u hwndfb=%u curfb=%u",
      tally.attempts, tally.ok, tally.clipped, tally.clipped_rejected,
      tally.no_context, tally.session_rejected, tally.no_view,
      tally.no_selection, tally.no_layout, tally.notext, tally.empty_rect,
      tally.disconnected, tally.placed, tally.kept, tally.hidden,
      tally.show_failed, tally.hwnd_fallback, tally.cursor_fallback);
  if (written <= 0) return;
  AppendLine("caret-tally", tail);
}

}  // namespace focus
