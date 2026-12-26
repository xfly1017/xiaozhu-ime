// tools/focus-register/focus_register.cpp — TSF 注册/卸载工具
//
// install/uninstall 会写注册表并调用 TSF 注册接口，status 为只读查询。
//
// 用法：
//   focus-register.exe install    注册输入法
//   focus-register.exe uninstall  卸载并清理注册项
//   focus-register.exe status     只读查询注册状态（不修改任何东西）
//   focus-register.exe probe-com  只读核对 COM 实际加载的输入法 DLL
//   focus-register.exe enable-user      启用当前用户的中文语言档案
//   focus-register.exe apply-user       将输入法添加到当前会话切换列表
//   focus-register.exe remove-user      从当前会话切换列表移除输入法
//   focus-register.exe activate-session 临时激活当前桌面的中文语言档案
//   focus-register.exe --dry-run  打印将要执行的动作，不实际修改
//
// 权限边界：COM CLSID 写入 HKLM 和 HKCU；系统级安装需要管理员权限。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include <windows.h>
#include <msctf.h>
#include <shlobj.h>
#include <conio.h>
#include <cstdarg>
#include <cwchar>
#include <cwctype>
#include <cstdio>
#include <string>
#include <vector>

#include "tsf/FocusGuids.h"

namespace {

using std::wstring;

// UTF-8 安全的行输出。
// 直接用 wprintf 在控制台非 UTF-8 代码页下会丢字甚至截断；
// 这里统一走 WriteConsoleW，由系统负责 Unicode → 当前代码页转换。
void PrintLine(const wchar_t* fmt, ...) {
  wchar_t buf[1024];
  va_list args;
  va_start(args, fmt);
  const int n = _vsnwprintf_s(buf, _countof(buf), _TRUNCATE, fmt, args);
  va_end(args);
  if (n < 0) return;
  int content_length = n;
  while (content_length > 0 &&
         (buf[content_length - 1] == L'\n' ||
          buf[content_length - 1] == L'\r')) {
    --content_length;
  }

  DWORD written = 0;
  const HANDLE h = ::GetStdHandle(STD_OUTPUT_HANDLE);
  DWORD mode = 0;
  const wchar_t tail[2] = {L'\r', L'\n'};
  if (h != INVALID_HANDLE_VALUE && ::GetConsoleMode(h, &mode)) {
    ::WriteConsoleW(h, buf, static_cast<DWORD>(content_length), &written,
                    nullptr);
    ::WriteConsoleW(h, tail, 2, &written, nullptr);
  } else {
    // 管道输出 UTF-8，避免调用端把 UTF-16 字节误读成乱码。
    const std::wstring line(buf, content_length);
    const std::wstring with_tail = line + tail[0] + tail[1];
    const int bytes = ::WideCharToMultiByte(
        CP_UTF8, 0, with_tail.c_str(), static_cast<int>(with_tail.size()),
        nullptr, 0, nullptr, nullptr);
    if (bytes > 0) {
      std::string utf8(static_cast<size_t>(bytes), '\0');
      ::WideCharToMultiByte(CP_UTF8, 0, with_tail.c_str(),
                            static_cast<int>(with_tail.size()), utf8.data(),
                            bytes, nullptr, nullptr);
      ::WriteFile(h, utf8.data(), static_cast<DWORD>(utf8.size()), &written,
                  nullptr);
    }
  }
}

std::wstring ExeDir() {
  wchar_t buf[MAX_PATH] = {0};
  const DWORD n = ::GetModuleFileNameW(nullptr, buf, MAX_PATH);
  std::wstring path(buf, n);
  const size_t pos = path.find_last_of(L"\\/");
  return pos == std::wstring::npos ? std::wstring(L".") : path.substr(0, pos);
}

std::wstring DllPath() { return ExeDir() + L"\\focus_tsf.dll"; }

// 语言档案里登记的图标文件。系统输入指示器画的就是它。
// 找不到时退回 DLL 本身（DLL 里没有图标资源，但至少路径有效，不会写错值）。
std::wstring IconPath() {
  const std::wstring ico = ExeDir() + L"\\focus.ico";
  return ::GetFileAttributesW(ico.c_str()) != INVALID_FILE_ATTRIBUTES ? ico
                                                                     : DllPath();
}

std::wstring GuidToString(REFGUID g) {
  wchar_t buf[64] = {0};
  ::StringFromGUID2(g, buf, 64);
  return buf;  // COM 的 CLSID 注册表键名必须保留大括号。
}

bool ProbeComServer() {
  const HRESULT initialized = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (FAILED(initialized)) {
    PrintLine(L"COM 初始化失败：0x%08X\n", initialized);
    return false;
  }
  ITfTextInputProcessor* tip = nullptr;
  const HRESULT hr = ::CoCreateInstance(
      focus::kClsidTip, nullptr, CLSCTX_INPROC_SERVER,
      IID_ITfTextInputProcessor, reinterpret_cast<void**>(&tip));
  if (FAILED(hr) || tip == nullptr) {
    PrintLine(L"COM 实例化失败：0x%08X\n", hr);
    ::CoUninitialize();
    return false;
  }
  HMODULE module = nullptr;
  const auto vtable = *reinterpret_cast<void***>(tip);
  const BOOL found = ::GetModuleHandleExW(
      GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
          GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
      reinterpret_cast<LPCWSTR>(vtable[0]), &module);
  wchar_t path[32768] = {};
  const DWORD length = found ? ::GetModuleFileNameW(module, path, _countof(path)) : 0;
  tip->Release();
  ::CoUninitialize();
  if (length == 0 || length == _countof(path)) {
    PrintLine(L"无法读取 COM 实际加载的 DLL 路径\n");
    return false;
  }
  PrintLine(L"COM 实际加载：%s\n", path);
  return true;
}

bool RegisterClsidAt(HKEY root, const wchar_t* scope) {
  const std::wstring key =
      L"SOFTWARE\\Classes\\CLSID\\" + GuidToString(focus::kClsidTip);
  HKEY hk = nullptr;
  if (::RegCreateKeyExW(root, key.c_str(), 0, nullptr,
                        REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hk,
                        nullptr) != ERROR_SUCCESS) {
    PrintLine(L"[失败] 无法创建注册表键 %s\n", key.c_str());
    return false;
  }
  const LONG name_rc = ::RegSetValueExW(
      hk, L"", 0, REG_SZ,
      reinterpret_cast<const BYTE*>(focus::kDisplayNameZh),
      static_cast<DWORD>(sizeof(focus::kDisplayNameZh)));
  ::RegCloseKey(hk);
  if (name_rc != ERROR_SUCCESS) return false;

  const std::wstring key2 = key + L"\\InprocServer32";
  if (::RegCreateKeyExW(root, key2.c_str(), 0, nullptr,
                        REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hk,
                        nullptr) != ERROR_SUCCESS) {
    return false;
  }
  const std::wstring dll = DllPath();
  const LONG dll_rc = ::RegSetValueExW(
      hk, L"", 0, REG_SZ, reinterpret_cast<const BYTE*>(dll.c_str()),
      static_cast<DWORD>((dll.size() + 1) * sizeof(wchar_t)));
  const LONG threading_rc = ::RegSetValueExW(
      hk, L"ThreadingModel", 0, REG_SZ,
      reinterpret_cast<const BYTE*>(L"Apartment"),
      static_cast<DWORD>(sizeof(L"Apartment")));
  ::RegCloseKey(hk);
  if (dll_rc != ERROR_SUCCESS || threading_rc != ERROR_SUCCESS) return false;

  PrintLine(L"[完成] %s CLSID 已注册：%s\n", scope, key.c_str());
  return true;
}

bool RegisterClsid() {
  if (!RegisterClsidAt(HKEY_LOCAL_MACHINE, L"HKLM")) return false;
  return RegisterClsidAt(HKEY_CURRENT_USER, L"HKCU");
}

bool UnregisterClsidAt(HKEY root, const wchar_t* scope) {
  const std::wstring key =
      L"SOFTWARE\\Classes\\CLSID\\" + GuidToString(focus::kClsidTip);
  const LONG rc = ::RegDeleteTreeW(root, key.c_str());
  PrintLine(L"[%s] 清理 %s CLSID 注册项 %s\n",
               rc == ERROR_SUCCESS ? L"完成" : L"跳过", scope, key.c_str());
  return rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND;
}

bool UnregisterClsid() {
  const bool machine = UnregisterClsidAt(HKEY_LOCAL_MACHINE, L"HKLM");
  const bool user = UnregisterClsidAt(HKEY_CURRENT_USER, L"HKCU");
  return machine && user;
}

bool RegisterProfile() {
  HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (FAILED(hr)) return false;

  bool ok = false;
  ITfInputProcessorProfileMgr* mgr = nullptr;
  hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr,
                        CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfileMgr,
                        reinterpret_cast<void**>(&mgr));
  if (SUCCEEDED(hr) && mgr != nullptr) {
    // SDK 真实签名：
    //   RegisterProfile(rclsid, langid, guidProfile, pchDesc, cchDesc,
    //                  pchIconFile, cchFile, uIconIndex, hklsubstitute,
    //                  dwPreferredLayout, bEnabledByDefault, dwFlags)
    //
    // ⚠️ pchIconFile 不能省（2026-10-26 实测对比微信输入法）：
    //    任务栏那个输入法图标画的是**语言档案的 IconFile/IconIndex**
    //    （微信：IconFile = wetype_tip.dll, IconIndex = 0）。
    //    传 nullptr 时系统没有图标可用，只能退回去画语言简称 ——
    //    用户看到的就是那个多余的「简体」。
    const LANGID langid = 0x0804;  // zh-CN
    const ULONG cch_desc =
        static_cast<ULONG>(wcslen(focus::kDisplayNameZh) + 1);
    const std::wstring icon = IconPath();
    hr = mgr->RegisterProfile(focus::kClsidTip, langid, focus::kProfileFocusZh,
                              focus::kDisplayNameZh, cch_desc,
                              icon.c_str(),
                              static_cast<ULONG>(icon.size() + 1), 0, nullptr,
                              0, TRUE, 0);
    if (FAILED(hr)) {
      PrintLine(L"[提示] RegisterProfile hr=0x%08X，尝试兼容注册接口\n",
                static_cast<unsigned>(hr));
      ITfInputProcessorProfiles* legacy = nullptr;
      hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr,
                            CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfiles,
                            reinterpret_cast<void**>(&legacy));
      if (SUCCEEDED(hr) && legacy != nullptr) {
        hr = legacy->Register(focus::kClsidTip);
        if (SUCCEEDED(hr)) {
          hr = legacy->AddLanguageProfile(
              focus::kClsidTip, langid, focus::kProfileFocusZh,
              focus::kDisplayNameZh, cch_desc, nullptr, 0, 0);
          if (FAILED(hr)) legacy->Unregister(focus::kClsidTip);
        }
        legacy->Release();
      }
    }
    if (SUCCEEDED(hr)) {
      PrintLine(L"[完成] 语言档案已注册（zh-CN）\n");
      ok = true;
    } else {
      PrintLine(L"[失败] TSF 语言档案注册 hr=0x%08X\n",
                static_cast<unsigned>(hr));
    }
    mgr->Release();
  } else {
    PrintLine(L"[失败] 无法创建 ProfileMgr hr=0x%08X\n", static_cast<unsigned>(hr));
  }

  CoUninitialize();
  return ok;
}

bool UnregisterProfile() {
  HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (FAILED(hr)) return false;

  bool ok = true;
  ITfInputProcessorProfileMgr* mgr = nullptr;
  hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr,
                        CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfileMgr,
                        reinterpret_cast<void**>(&mgr));
  if (SUCCEEDED(hr) && mgr != nullptr) {
    // SDK 真实签名：UnregisterProfile(rclsid, langid, guidProfile, dwFlags)
    hr = mgr->UnregisterProfile(focus::kClsidTip, 0x0804,
                                focus::kProfileFocusZh, 0);
    if (FAILED(hr)) {
      ITfInputProcessorProfiles* legacy = nullptr;
      const HRESULT created = CoCreateInstance(
          CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
          IID_ITfInputProcessorProfiles,
          reinterpret_cast<void**>(&legacy));
      if (SUCCEEDED(created) && legacy != nullptr) {
        hr = legacy->Unregister(focus::kClsidTip);
        legacy->Release();
      }
    }
    PrintLine(L"[%s] 注销语言档案 hr=0x%08X\n",
                 SUCCEEDED(hr) ? L"完成" : L"跳过", static_cast<unsigned>(hr));
    ok = SUCCEEDED(hr);
    mgr->Release();
  }
  CoUninitialize();
  return ok;
}

bool UserProfileState(bool enable) {
  const HRESULT initialized = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (FAILED(initialized)) return false;
  ITfInputProcessorProfiles* profiles = nullptr;
  HRESULT hr = ::CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr,
                                  CLSCTX_INPROC_SERVER,
                                  IID_ITfInputProcessorProfiles,
                                  reinterpret_cast<void**>(&profiles));
  if (SUCCEEDED(hr) && profiles != nullptr) {
    if (enable) {
      hr = profiles->EnableLanguageProfile(focus::kClsidTip, 0x0804,
                                            focus::kProfileFocusZh, TRUE);
      PrintLine(L"当前用户启用请求 : hr=0x%08X\n",
                static_cast<unsigned>(hr));
    }
    if (SUCCEEDED(hr)) {
      BOOL is_enabled = FALSE;
      hr = profiles->IsEnabledLanguageProfile(
          focus::kClsidTip, 0x0804, focus::kProfileFocusZh, &is_enabled);
      PrintLine(L"当前用户档案状态 : %s (hr=0x%08X)\n",
                SUCCEEDED(hr) ? (is_enabled ? L"已启用" : L"未启用")
                              : L"查询失败",
                static_cast<unsigned>(hr));
      if (enable && SUCCEEDED(hr) && !is_enabled) hr = E_FAIL;
    }
    profiles->Release();
  } else {
    PrintLine(L"当前用户档案状态 : 无法创建 Profiles (hr=0x%08X)\n",
              static_cast<unsigned>(hr));
  }
  ::CoUninitialize();
  return SUCCEEDED(hr);
}

bool ApplyUserInputMethod(bool remove) {
  wchar_t system_dir[MAX_PATH] = {};
  const UINT length = ::GetSystemDirectoryW(system_dir, MAX_PATH);
  if (length == 0 || length >= MAX_PATH) return false;
  const std::wstring input_dll = std::wstring(system_dir) + L"\\input.dll";
  HMODULE module = ::LoadLibraryW(input_dll.c_str());
  if (module == nullptr) {
    PrintLine(L"加载 input.dll 失败 : Win32=%u\n", ::GetLastError());
    return false;
  }
  using InstallLayoutOrTip = BOOL(WINAPI*)(LPCWSTR, DWORD);
  const auto install = reinterpret_cast<InstallLayoutOrTip>(
      ::GetProcAddress(module, "InstallLayoutOrTip"));
  if (install == nullptr) {
    PrintLine(L"找不到 InstallLayoutOrTip : Win32=%u\n", ::GetLastError());
    ::FreeLibrary(module);
    return false;
  }
  const std::wstring tip = L"0x0804:" + GuidToString(focus::kClsidTip) +
                           GuidToString(focus::kProfileFocusZh);
  ::SetLastError(ERROR_SUCCESS);
  const BOOL applied = install(tip.c_str(), remove ? 0x00000001 : 0);
  const DWORD error = ::GetLastError();
  ::FreeLibrary(module);
  PrintLine(L"%s当前用户输入法 : %s (Win32=%u)\n",
            remove ? L"移除" : L"添加",
            applied ? L"成功" : L"失败", error);
  return applied != FALSE;
}

void PrintEnabledInputMethods() {
  struct LayoutOrTipProfile {
    DWORD profile_type;
    LANGID langid;
    CLSID clsid;
    GUID profile;
    GUID category;
    DWORD substitute_layout;
    DWORD flags;
    wchar_t id[MAX_PATH];
  };
  using EnumEnabledLayoutOrTip = UINT(WINAPI*)(
      LPCWSTR, LPCWSTR, LPCWSTR, LayoutOrTipProfile*, UINT);
  wchar_t system_dir[MAX_PATH] = {};
  const UINT length = ::GetSystemDirectoryW(system_dir, MAX_PATH);
  if (length == 0 || length >= MAX_PATH) return;
  const std::wstring input_dll = std::wstring(system_dir) + L"\\input.dll";
  HMODULE module = ::LoadLibraryW(input_dll.c_str());
  if (module == nullptr) return;
  const auto enumerate = reinterpret_cast<EnumEnabledLayoutOrTip>(
      ::GetProcAddress(module, "EnumEnabledLayoutOrTip"));
  if (enumerate != nullptr) {
    const UINT count = enumerate(nullptr, nullptr, nullptr, nullptr, 0);
    std::vector<LayoutOrTipProfile> profiles(count);
    const UINT copied = count == 0 ? 0 : enumerate(
        nullptr, nullptr, nullptr, profiles.data(), count);
    PrintLine(L"当前用户启用项 : %u\n", copied);
    for (UINT i = 0; i < copied; ++i) {
      PrintLine(L"  %s type=%u flags=0x%08X category=%s\n",
                profiles[i].id, profiles[i].profile_type, profiles[i].flags,
                GuidToString(profiles[i].category).c_str());
    }
  }
  ::FreeLibrary(module);
}

bool ActivateSessionProfile(REFCLSID clsid, REFGUID profile) {
  const HRESULT initialized = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (FAILED(initialized)) return false;
  ITfInputProcessorProfileMgr* mgr = nullptr;
  HRESULT hr = ::CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr,
                                  CLSCTX_INPROC_SERVER,
                                  IID_ITfInputProcessorProfileMgr,
                                  reinterpret_cast<void**>(&mgr));
  if (SUCCEEDED(hr) && mgr != nullptr) {
    hr = mgr->ActivateProfile(
        TF_PROFILETYPE_INPUTPROCESSOR, 0x0804, clsid,
        profile, nullptr,
        TF_IPPMF_FORSESSION | TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE);
    PrintLine(L"会话激活请求 : hr=0x%08X\n", static_cast<unsigned>(hr));
    TF_INPUTPROCESSORPROFILE active = {};
    const HRESULT checked = mgr->GetActiveProfile(GUID_TFCAT_TIP_KEYBOARD,
                                                   &active);
    PrintLine(L"当前活动档案 : hr=0x%08X, clsid=%s, profile=%s\n",
              static_cast<unsigned>(checked),
              GuidToString(active.clsid).c_str(),
              GuidToString(active.guidProfile).c_str());
    const bool matches = checked == S_OK &&
                         IsEqualGUID(active.clsid, clsid) &&
                         IsEqualGUID(active.guidProfile, profile);
    mgr->Release();
    ::CoUninitialize();
    return hr == S_OK && matches;
  }
  PrintLine(L"会话激活请求 : 无法创建 ProfileMgr (hr=0x%08X)\n",
            static_cast<unsigned>(hr));
  ::CoUninitialize();
  return false;
}

bool RegisterKeyboardCategory(bool remove) {
  HRESULT hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (FAILED(hr)) return false;
  ITfCategoryMgr* categories = nullptr;
  hr = ::CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER,
                          IID_ITfCategoryMgr,
                          reinterpret_cast<void**>(&categories));
  if (SUCCEEDED(hr) && categories != nullptr) {
    if (remove) {
      hr = categories->UnregisterCategory(
          focus::kClsidTip, GUID_TFCAT_TIP_KEYBOARD, focus::kClsidTip);
    } else {
      hr = categories->RegisterCategory(
          focus::kClsidTip, GUID_TFCAT_TIP_KEYBOARD, focus::kClsidTip);
    }
    categories->Release();
  }
  ::CoUninitialize();
  PrintLine(L"[%s] 键盘输入法类别 hr=0x%08X\n",
            SUCCEEDED(hr) ? L"完成" : L"失败", static_cast<unsigned>(hr));
  return SUCCEEDED(hr);
}

// 能力声明：只声明**我们真的实现了**的那几项，逐条对应代码事实。
// 对照微信输入法的 TIP 树，它比我们多声明了 6 项；这里按需取 3 项：
//   INPUTMODECOMPARTMENT —— 我们确实维护 GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION
//   UIELEMENTENABLED     —— 我们确实弹候选窗
//   SYSTRAYSUPPORT       —— 我们希望出现在任务栏输入指示器区域
// 不声明 COMLESS / IMMERSIVESUPPORT / SECUREMODE：没有相应实现，声明了只是撒谎。
bool RegisterCapabilities(bool remove) {
  struct Capability {
    REFGUID guid;
    const wchar_t* name;
  };
  const Capability capabilities[] = {
      {GUID_TFCAT_TIPCAP_INPUTMODECOMPARTMENT, L"输入模式隔间"},
      {GUID_TFCAT_TIPCAP_UIELEMENTENABLED, L"UI 元素（候选窗）"},
      {GUID_TFCAT_TIPCAP_SYSTRAYSUPPORT, L"系统托盘支持"},
  };

  HRESULT init = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  const bool need_uninit = SUCCEEDED(init);
  if (init == RPC_E_CHANGED_MODE) init = S_OK;
  if (FAILED(init)) return false;

  bool ok = true;
  ITfCategoryMgr* categories = nullptr;
  const HRESULT created = ::CoCreateInstance(
      CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr,
      reinterpret_cast<void**>(&categories));
  if (SUCCEEDED(created) && categories != nullptr) {
    for (const Capability& capability : capabilities) {
      const HRESULT hr =
          remove ? categories->UnregisterCategory(focus::kClsidTip,
                                                  capability.guid,
                                                  focus::kClsidTip)
                 : categories->RegisterCategory(focus::kClsidTip,
                                                capability.guid,
                                                focus::kClsidTip);
      PrintLine(L"[%s] 能力声明 %s hr=0x%08X\n",
                SUCCEEDED(hr) ? L"完成" : L"失败", capability.name,
                static_cast<unsigned>(hr));
      if (FAILED(hr)) ok = false;
    }
    categories->Release();
  } else {
    PrintLine(L"[失败] 无法创建 CategoryMgr hr=0x%08X\n",
              static_cast<unsigned>(created));
    ok = false;
  }
  if (need_uninit) ::CoUninitialize();

  // TIP 总开关。微信输入法这里是 REG_SZ "1"。
  const std::wstring tip_root =
      L"SOFTWARE\\Microsoft\\CTF\\TIP\\" + GuidToString(focus::kClsidTip);
  if (remove) {
    HKEY key = nullptr;
    if (::RegOpenKeyExW(HKEY_LOCAL_MACHINE, tip_root.c_str(), 0,
                        KEY_SET_VALUE, &key) == ERROR_SUCCESS) {
      ::RegDeleteValueW(key, L"Enable");
      ::RegCloseKey(key);
    }
  } else {
    HKEY key = nullptr;
    if (::RegCreateKeyExW(HKEY_LOCAL_MACHINE, tip_root.c_str(), 0, nullptr,
                          REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &key,
                          nullptr) == ERROR_SUCCESS) {
      const LONG rc = ::RegSetValueExW(
          key, L"Enable", 0, REG_SZ,
          reinterpret_cast<const BYTE*>(L"1"), static_cast<DWORD>(sizeof(L"1")));
      if (rc != ERROR_SUCCESS) ok = false;
      ::RegCloseKey(key);
      PrintLine(L"[%s] TIP Enable=1\n", rc == ERROR_SUCCESS ? L"完成" : L"失败");
    } else {
      ok = false;
    }
  }
  return ok;
}

bool HasRegistryKey(HKEY root, const std::wstring& path) {
  HKEY key = nullptr;
  if (::RegOpenKeyExW(root, path.c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS)
    return false;
  ::RegCloseKey(key);
  return true;
}

// 只读查询：绝不修改系统状态。
void PrintStatus() {
  PrintLine(L"=== 专注输入法注册状态（只读查询）===\n");
  PrintLine(L"DLL 路径      : %s\n", DllPath().c_str());
  PrintLine(L"CLSID         : %s\n",
               GuidToString(focus::kClsidTip).c_str());
  PrintLine(L"语言档案(中)  : %s\n",
               GuidToString(focus::kProfileFocusZh).c_str());
  PrintLine(L"语言档案(英)  : %s\n",
               GuidToString(focus::kProfileFocusEn).c_str());

  const std::wstring key =
      L"SOFTWARE\\Classes\\CLSID\\" + GuidToString(focus::kClsidTip) +
      L"\\InprocServer32";
  PrintLine(L"系统 COM 注册  : %s\n",
             HasRegistryKey(HKEY_LOCAL_MACHINE, key) ? L"已注册" : L"未注册");
  HKEY hk = nullptr;
  if (::RegOpenKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, KEY_READ, &hk) ==
      ERROR_SUCCESS) {
    wchar_t val[MAX_PATH] = {0};
    DWORD sz = sizeof(val);
    if (::RegQueryValueExW(hk, L"", nullptr, nullptr,
                           reinterpret_cast<BYTE*>(val), &sz) ==
        ERROR_SUCCESS) {
      PrintLine(L"注册状态      : 已注册 → %s\n", val);
    } else {
      PrintLine(L"注册状态      : 键存在但无默认 DLL 值\n");
    }
    ::RegCloseKey(hk);
  } else {
    PrintLine(L"注册状态      : 未注册\n");
  }

  const std::wstring dll = DllPath();
  PrintLine(L"DLL 是否存在  : %s\n",
               ::GetFileAttributesW(dll.c_str()) != INVALID_FILE_ATTRIBUTES
                   ? L"是"
                   : L"否（需先构建）");
  const std::wstring tip_root =
      L"SOFTWARE\\Microsoft\\CTF\\TIP\\" + GuidToString(focus::kClsidTip);
  const std::wstring profile = tip_root +
      L"\\LanguageProfile\\0x00000804\\" +
      GuidToString(focus::kProfileFocusZh);
  PrintLine(L"TSF 语言档案 : %s\n",
            HasRegistryKey(HKEY_LOCAL_MACHINE, profile) ? L"已注册" : L"未注册");
  const std::wstring category = tip_root + L"\\Category\\Category\\" +
       GuidToString(GUID_TFCAT_TIP_KEYBOARD) + L"\\" +
       GuidToString(focus::kClsidTip);
  PrintLine(L"键盘输入类别  : %s\n",
            HasRegistryKey(HKEY_LOCAL_MACHINE, category) ? L"已注册" : L"未注册");
  struct NamedGuid {
    const wchar_t* label;
    GUID guid;
  };
  const NamedGuid caps[] = {
      {L"输入模式隔间  ", GUID_TFCAT_TIPCAP_INPUTMODECOMPARTMENT},
      {L"UI 元素      ", GUID_TFCAT_TIPCAP_UIELEMENTENABLED},
      {L"托盘支持     ", GUID_TFCAT_TIPCAP_SYSTRAYSUPPORT},
  };
  for (const NamedGuid& cap : caps) {
    const std::wstring path = tip_root + L"\\Category\\Category\\" +
                              GuidToString(cap.guid) + L"\\" +
                              GuidToString(focus::kClsidTip);
    PrintLine(L"%s: %s\n", cap.label,
              HasRegistryKey(HKEY_LOCAL_MACHINE, path) ? L"已声明" : L"未声明");
  }
  const std::wstring profile_key = tip_root + L"\\LanguageProfile\\0x00000804\\" +
                                   GuidToString(focus::kProfileFocusZh);
  PrintLine(L"档案图标      : %s\n",
            HasRegistryKey(HKEY_LOCAL_MACHINE, profile_key)
                ? L"见 IconFile 值"
                : L"档案缺失");
  UserProfileState(false);
  PrintEnabledInputMethods();
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  if (argc < 2) {
    PrintLine(L"用法：focus-register <install|uninstall|status|probe-com|update-user-com|enable-user|apply-user|remove-user|activate-session|activate-system|--dry-run>\n");
    PrintLine(L"注意：本工具会修改注册表。执行 install 前请确认已获得许可。\n");
    return 1;
  }

  const std::wstring cmd = argv[1];

  if (cmd == L"status") {
    PrintStatus();
    return 0;
  }
  if (cmd == L"probe-com") {
    return ProbeComServer() ? 0 : 1;
  }

  if (cmd == L"update-user-com") {
    return RegisterClsidAt(HKEY_CURRENT_USER, L"HKCU") ? 0 : 1;
  }

  if (cmd == L"enable-user") {
    return UserProfileState(true) ? 0 : 1;
  }
  if (cmd == L"apply-user") {
    return ApplyUserInputMethod(false) ? 0 : 1;
  }
  if (cmd == L"remove-user") {
    return ApplyUserInputMethod(true) ? 0 : 1;
  }

  if (cmd == L"activate-session") {
    return ActivateSessionProfile(focus::kClsidTip,
                                  focus::kProfileFocusZh) ? 0 : 1;
  }
  if (cmd == L"activate-system") {
    CLSID clsid = {};
    GUID profile = {};
    if (FAILED(::CLSIDFromString(
            L"{86598FB9-66A2-463E-B9C2-AEB906D477AD}", &clsid)) ||
        FAILED(::CLSIDFromString(
            L"{607FDF85-FCC8-4DBD-A365-41296F980C9C}", &profile))) {
      return 1;
    }
    return ActivateSessionProfile(clsid, profile) ? 0 : 1;
  }

  if (cmd == L"install") {
    PrintLine(L"将要执行：注册 HKLM/HKCU CLSID + TSF 语言档案\n");
    if (!RegisterClsid()) {
      return 1;
    }
    if (!RegisterProfile()) {
      UnregisterClsid();
      return 2;
    }
    if (!RegisterKeyboardCategory(false)) {
      UnregisterProfile();
      UnregisterClsid();
      return 3;
    }
    if (!RegisterCapabilities(false)) {
      PrintLine(L"[警告] 能力声明未全部写入；输入法仍可用，但任务栏图标可能退化为语言名。\n");
    }
    PrintLine(L"提示：在系统「语言和区域」中添加输入法，或直接重启文本服务。\n");
    return 0;
  }

  if (cmd == L"uninstall") {
    PrintLine(L"将要执行：注销语言档案并清理 HKLM/HKCU 注册项\n");
    RegisterCapabilities(true);
    RegisterKeyboardCategory(true);
    UnregisterProfile();
    return UnregisterClsid() ? 0 : 1;
  }

  if (cmd == L"--dry-run") {
    PrintLine(L"[演练模式] 将执行以下动作（不实际修改）：\n");
    PrintLine(L"  1. 创建 HKLM/HKCU\\SOFTWARE\\Classes\\CLSID\\%s\n",
                 GuidToString(focus::kClsidTip).c_str());
    PrintLine(L"  2. 写入 InprocServer32 → %s\n", DllPath().c_str());
    PrintLine(L"  3. RegisterProfile（中文，zh-CN）\n");
    PrintLine(L"  4. RegisterCategory（键盘输入法）\n");
    return 0;
  }

  PrintLine(L"未知命令：%s\n", cmd.c_str());
  return 1;
}
