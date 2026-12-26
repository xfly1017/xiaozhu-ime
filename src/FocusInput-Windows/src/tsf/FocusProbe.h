// tsf/FocusProbe.h — TSF 阶段诊断日志
//
// 为什么需要它
// ------------
// 输入法跑在别人的进程里，出问题时无法附加调试器，也无法要求用户
// 复现「一会有一会没有」。唯一可行的手段是让 DLL 自己把「走到哪一步、
// 哪一步失败」写进文件，事后按 pid 对号入座。
//
// 隐私红线（与 docs/ARCHITECTURE.md §8 一致）
// -------------------------------------------
// 本接口**只接受阶段名与一个整数**（HRESULT / 键码 / 计数）。
// 刻意不提供接受字符串的入口，从接口层面排除「把用户输入写进日志」。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_TSF_FOCUS_PROBE_H_
#define FOCUS_TSF_FOCUS_PROBE_H_

#include <windows.h>

#include <string>

namespace focus {

// 前置声明：完整定义在 tsf/CaretPositioner.h。
// 刻意不 include 它，避免让只要一行日志的调用方被迫拖进 msctf 类型。
struct CaretTally;

// 追加一条记录到 %APPDATA%\FocusInput\log\tsf-<pid>.log。
//
// stage  : 阶段名（ASCII，建议 < 24 字符）
// detail : HRESULT / 键码 / 计数
// failed : 为 true 时行尾追加 " FAIL"，便于 grep
//
// 环境变量 FOCUS_TSF_PROBE=0 可关闭（默认开启）。
void ProbeLog(const char* stage, unsigned detail, bool failed = false);

// 单行记录，带显式 win32 错误码。
void ProbeLogWin32(const char* stage, DWORD error);

// 记录宿主进程身份：PID + 可执行文件名（**只有 basename**）。
//
// 隐私红线：只接受 ASCII、且不含 '\\' '/' ':' 的名字；任何一个字符不满足
// 就整条丢弃，绝不写日志。从实现层面保证"不会把路径、标题、输入内容写出去"。
void ProbeHostIdentity(DWORD pid, const wchar_t* exe_basename);

// 前台窗口换了进程时才真正查询一次（内部缓存 + 节流），供按键热路径调用。
// 单次调用只付一次 GetForegroundWindow 的代价，进程名查询最多每 1.5 秒一次。
void RefreshHostIdentityIfChanged();

// 落一行定位结果累计（见 tsf/CaretPositioner.h 的 CaretTally）。
//
// 只接受一个计数结构，不接受任何文本 —— 与 ProbeLog 同一条隐私红线。
// 行格式固定为 "caret-tally at=.. ok=.. ..."，供分析脚本按 pid 求和。
void ProbeCaretTally(const CaretTally& tally);

// 当前进程的日志文件绝对路径（可能为空：无法创建目录时）。
std::wstring ProbeLogPath();

class ProbeDuration {
 public:
  explicit ProbeDuration(const char* stage) : stage_(stage) {
    wchar_t value[2] = {};
    enabled_ = ::GetEnvironmentVariableW(L"FOCUS_TSF_PERF", value, 2) == 1 &&
               value[0] == L'1';
    if (enabled_) started_ = ::GetTickCount64();
  }
  ~ProbeDuration() {
    if (enabled_)
      ProbeLog(stage_, static_cast<unsigned>(::GetTickCount64() - started_));
  }
  ProbeDuration(const ProbeDuration&) = delete;
  ProbeDuration& operator=(const ProbeDuration&) = delete;
 private:
  const char* stage_;
  bool enabled_ = false;
  ULONGLONG started_ = 0;
};

}  // namespace focus

#endif  // FOCUS_TSF_FOCUS_PROBE_H_
