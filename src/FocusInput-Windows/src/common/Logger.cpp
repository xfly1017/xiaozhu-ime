// common/Logger.cpp
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include "common/Logger.h"

#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>

#if FOCUS_ENABLE_LOGGING
#include <windows.h>
#endif

namespace focus {
namespace {

std::mutex& Mutex() {
  static std::mutex m;
  return m;
}

FILE*& Sink() {
  static FILE* f = nullptr;
  return f;
}

LogLevel& Level() {
  static LogLevel lvl = LogLevel::kInfo;
  return lvl;
}

const char* LevelName(LogLevel l) {
  switch (l) {
    case LogLevel::kTrace: return "TRACE";
    case LogLevel::kDebug: return "DEBUG";
    case LogLevel::kInfo:  return "INFO";
    case LogLevel::kWarn:  return "WARN";
    case LogLevel::kError: return "ERROR";
    case LogLevel::kOff:   return "OFF";
  }
  return "?";
}

}  // namespace

LogLevel LoggerGetLevel() { return Level(); }

bool LoggerInit(const std::wstring& log_name) {
  std::lock_guard<std::mutex> lock(Mutex());
  if (Sink() != nullptr) {
    return true;  // 幂等
  }
  if (log_name.empty()) {
    return true;  // 只进调试器
  }
  _wfopen_s(&Sink(), log_name.c_str(), L"w, ccs=UTF-8");
  return Sink() != nullptr;
}

void LoggerShutdown() {
  std::lock_guard<std::mutex> lock(Mutex());
  if (Sink() != nullptr) {
    fclose(Sink());
    Sink() = nullptr;
  }
}

bool LoggerEnabled() { return Sink() != nullptr && Level() != LogLevel::kOff; }

void LogKeyEvent(const char* component, KeyTag tag, const char* action) {
  if (!LoggerEnabled()) return;
  // 只记录键码与修饰键，绝不记录字符内容。
  LogWrite(LogLevel::kTrace, component, "key vk=0x%02X mod=0x%X action=%s",
           tag.vkey, tag.modifiers, action ? action : "?");
}

void LogWrite(LogLevel level, const char* component, const char* fmt, ...) {
  if (!LoggerEnabled()) return;
  if (level < Level()) return;

  char buffer[1024];
  va_list args;
  va_start(args, fmt);
  const int n = vsnprintf(buffer, sizeof(buffer), fmt, args);
  va_end(args);
  if (n < 0) return;

  std::lock_guard<std::mutex> lock(Mutex());
  FILE* out = Sink();
  if (out == nullptr) {
#if FOCUS_ENABLE_LOGGING
    ::OutputDebugStringA(buffer);
#endif
    return;
  }
  fprintf(out, "[%s][%s] %s\n", LevelName(level),
          component ? component : "?", buffer);
  fflush(out);
}

}  // namespace focus