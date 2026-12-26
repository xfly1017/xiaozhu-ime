// engine/KeyResult.h — 按键处理结果模型
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_ENGINE_KEY_RESULT_H_
#define FOCUS_ENGINE_KEY_RESULT_H_

#include <string>

namespace focus {

// 引擎对一次按键的裁决。
enum class KeyAction : int {
  kIgnored = 0,     // 引擎不关心，交给宿主（TSF）继续默认处理
  kProcess,          // 引擎已消费，宿主不得再传给编辑控件
  kCommit,           // 有文本上屏
  kCancel,           // 组合被取消
  kError,            // 引擎内部错误，宿主应安全降级
};

struct KeyResult {
  KeyAction action = KeyAction::kIgnored;

  // 上屏文本（UTF-16）。仅 action == kCommit 时非空。
  std::wstring commit_text;

  // kError 时的工程内描述，不含用户输入。
  std::string error_message;

  static KeyResult Ignored() { return KeyResult{KeyAction::kIgnored, {}, {}}; }
  static KeyResult Processed() { return KeyResult{KeyAction::kProcess, {}, {}}; }
  static KeyResult Commit(std::wstring text) {
    return KeyResult{KeyAction::kCommit, std::move(text), {}};
  }
  static KeyResult Cancel() { return KeyResult{KeyAction::kCancel, {}, {}}; }
  static KeyResult Error(std::string msg) {
    return KeyResult{KeyAction::kError, {}, std::move(msg)};
  }

  bool consumed() const {
    return action == KeyAction::kProcess || action == KeyAction::kCommit ||
           action == KeyAction::kCancel;
  }
};

}  // namespace focus

#endif  // FOCUS_ENGINE_KEY_RESULT_H_