// config/AppPaths.cpp
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include "config/AppPaths.h"

#include <filesystem>
#include <vector>

#include <windows.h>
#include <shlobj.h>

namespace focus {
namespace fs = std::filesystem;

AppPaths AppPaths::ForExecutable(const std::wstring& exe_path) {
  AppPaths p;
  std::error_code ec;
  const fs::path exe(exe_path);
  p.app_dir_ = exe.parent_path().wstring();
  p.user_dir_ = DefaultUserDir();
  return p;
}

AppPaths AppPaths::ForTesting(std::wstring app_dir, std::wstring user_dir) {
  AppPaths p;
  p.app_dir_ = std::move(app_dir);
  p.user_dir_ = std::move(user_dir);
  return p;
}

std::wstring AppPaths::DefaultUserDir() {
  PWSTR raw = nullptr;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr,
                                     &raw))) {
    std::wstring base(raw);
    CoTaskMemFree(raw);
    return (fs::path(base) / L"FocusInput").wstring();
  }
  // 兜底：环境变量。仅在 API 不可用时使用。
  wchar_t buf[MAX_PATH] = {0};
  const DWORD n = ::GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
  if (n > 0 && n < MAX_PATH) {
    return (fs::path(std::wstring(buf, n)) / L"FocusInput").wstring();
  }
  return L"FocusInput";
}

std::wstring AppPaths::resources_dir() const {
  return (fs::path(app_dir_) / L"resources").wstring();
}
std::wstring AppPaths::default_yaml() const {
  return (fs::path(resources_dir()) / L"default.yaml").wstring();
}
std::wstring AppPaths::schema_list() const {
  return (fs::path(resources_dir()) / L"schema_list.yaml").wstring();
}
std::wstring AppPaths::shared_data_dir() const {
  return (fs::path(resources_dir()) / L"share").wstring();
}
std::wstring AppPaths::user_config() const {
  return (fs::path(user_dir_) / L"default.yaml").wstring();
}
std::wstring AppPaths::user_db() const {
  return (fs::path(user_dir_) / L"userdb").wstring();
}
std::wstring AppPaths::user_custom() const {
  return (fs::path(user_dir_) / L"custom").wstring();
}
std::wstring AppPaths::build_dir() const {
  return (fs::path(user_dir_) / L"build").wstring();
}

Result<void> AppPaths::EnsureUserDirs() const {
  std::error_code ec;
  const wchar_t* kSubs[] = {L"", L"userdb", L"custom", L"build", L"log"};
  for (const wchar_t* sub : kSubs) {
    const fs::path p = (sub == nullptr || *sub == L'\0')
                           ? fs::path(user_dir_)
                           : (fs::path(user_dir_) / sub);
    fs::create_directories(p, ec);
    if (ec) {
      return Result<void>::Fail(ErrorCode::kIoError,
                                "创建用户目录失败: " + p.string());
    }
  }
  return Result<void>::Ok();
}

}  // namespace focus