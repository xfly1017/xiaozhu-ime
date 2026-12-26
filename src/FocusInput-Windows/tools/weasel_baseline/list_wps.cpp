#include <windows.h>
#include <tlhelp32.h>

#include <stdio.h>

int main() {
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return 1;
  PROCESSENTRY32W pe;
  pe.dwSize = sizeof(pe);
  if (!Process32FirstW(snap, &pe)) return 1;
  do {
    if (_wcsicmp(pe.szExeFile, L"wps.exe") != 0) continue;
    wprintf(L"PID %lu\n", pe.th32ProcessID);
    HANDLE mods = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pe.th32ProcessID);
    if (mods == INVALID_HANDLE_VALUE) {
      wprintf(L"  module_snap_fail %lu\n", GetLastError());
      continue;
    }
    MODULEENTRY32W me;
    me.dwSize = sizeof(me);
    if (Module32FirstW(mods, &me)) {
      do {
        wchar_t lower[MAX_PATH];
        wcsncpy_s(lower, me.szModule, _TRUNCATE);
        _wcslwr_s(lower);
        if (wcsstr(lower, L"weasel") || wcsstr(lower, L"rime") || wcsstr(lower, L"focus") ||
            wcsstr(lower, L"msctf") || wcsstr(lower, L"imm32")) {
          wprintf(L"  %s\n", me.szExePath);
        }
      } while (Module32NextW(mods, &me));
    }
    CloseHandle(mods);
  } while (Process32NextW(snap, &pe));
  CloseHandle(snap);
  return 0;
}
