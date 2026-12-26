// common/Logger.h — 专注输入法 Windows 版日志
//
// 隐私红线（本文件的硬约束）：
//   日志不得包含用户输入文本。只允许记录按键码、错误码、耗时、计数等元信息。
//   设计上通过「接口只接受整数键码」来保证，而非依赖调用方自觉。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_COMMON_LOGGER_H_
#define FOCUS_COMMON_LOGGER_H_

#include <string>

namespace focus {

enum class LogLevel {
  kTrace = 0,
  kDebug = 1,
  kInfo = 2,
  kWarn = 3,
  kError = 4,
  kOff = 5,
};

// 编译期由顶层 CMake 注入 FOCUS_ENABLE_LOGGING。
// 未定义时按关闭处理，避免有人误删编译定义后日志被静默打开。
#if !defined(FOCUS_ENABLE_LOGGING)
#define FOCUS_ENABLE_LOGGING 0
#endif

// 初始化日志。out_path 为空则只输出到调试器，不落盘。
// 调用方不应传入任何用户数据派生出的路径内容以外的信息。
bool LoggerInit(const std::wstring& log_name);
void LoggerShutdown();

bool LoggerEnabled();

// 允许记录的按键标识：为掩码后的虚拟键码或 TSF 键码，不含字符本身。
struct KeyTag {
  unsigned int vkey = 0;      // 虚拟键码，如 'A' -> 0x41
  unsigned int modifiers = 0; // kModShift 等掩码位

  static constexpr unsigned int kModShift = 0x01;
  static constexpr unsigned int kModCtrl = 0x02;
  static constexpr unsigned int kModAlt = 0x04;
};

void LogKeyEvent(const char* component, KeyTag tag, const char* action);

// 通用消息接口。fmt 仅接受格式化后的元信息；
// 禁止调用方把用户输入文本拼进来 —— 代码审查会在 TEST_PLAN.md 列为检查项。
void LogWrite(LogLevel level, const char* component, const char* fmt, ...);

#define FOCUS_LOG_INFO(comp, ...) \
  ::focus::LogWrite(::focus::LogLevel::kInfo, (comp), __VA_ARGS__)
#define FOCUS_LOG_WARN(comp, ...) \
  ::focus::LogWrite(::focus::LogLevel::kWarn, (comp), __VA_ARGS__)
#define FOCUS_LOG_ERROR(comp, ...) \
  ::focus::LogWrite(::focus::LogLevel::kError, (comp), __VA_ARGS__)
#define FOCUS_LOG_TRACE(comp, ...)                                     \
  do {                                                                 \
    if (::focus::LoggerEnabled() && ::focus::LogLevel::kTrace >=       \
                                       ::focus::LoggerGetLevel()) {    \
      ::focus::LogWrite(::focus::LogLevel::kTrace, (comp), __VA_ARGS__); \
    }                                                                  \
  } while (0)

LogLevel LoggerGetLevel();

}  // namespace focus

#endif  // FOCUS_COMMON_LOGGER_H_