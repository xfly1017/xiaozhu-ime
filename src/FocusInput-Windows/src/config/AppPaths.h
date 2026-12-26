// config/AppPaths.h — 路径管理
//
// 系统数据与用户数据严格分离（docs/ANDROID_INTEGRATION.md §5）：
//   系统数据（随更新覆盖）：安装目录 resources/
//   用户数据（永不覆盖）  ：%APPDATA%\FocusInput\
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_CONFIG_APP_PATHS_H_
#define FOCUS_CONFIG_APP_PATHS_H_

#include <string>

#include "common/Result.h"

namespace focus {

class AppPaths {
 public:
  // 从可执行文件位置推导安装根目录。
  static AppPaths ForExecutable(const std::wstring& exe_path);

  // 显式指定（测试用）。
  static AppPaths ForTesting(std::wstring app_dir, std::wstring user_dir);

  const std::wstring& app_dir() const { return app_dir_; }        // 安装根
  std::wstring resources_dir() const;                             // <app>/resources
  std::wstring default_yaml() const;                              // resources/default.yaml
  std::wstring schema_list() const;                               // resources/schema_list.yaml
  std::wstring shared_data_dir() const;                           // resources/share

  const std::wstring& user_dir() const { return user_dir_; }       // %APPDATA%\FocusInput
  std::wstring user_config() const;                               // <user>/default.yaml
  std::wstring user_db() const;                                   // <user>/userdb
  std::wstring user_custom() const;                               // <user>/custom
  std::wstring build_dir() const;                                 // <user>/build

  // 确保用户目录结构存在。
  Result<void> EnsureUserDirs() const;

  // 默认用户目录（%APPDATA%\FocusInput），未指定时用。
  static std::wstring DefaultUserDir();

 private:
  std::wstring app_dir_;
  std::wstring user_dir_;
};

}  // namespace focus

#endif  // FOCUS_CONFIG_APP_PATHS_H_