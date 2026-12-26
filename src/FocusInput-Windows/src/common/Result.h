// common/Result.h — 无异常错误传播
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_COMMON_RESULT_H_
#define FOCUS_COMMON_RESULT_H_

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace focus {

enum class ErrorCode : int32_t {
  kOk = 0,
  kInvalidArgument,
  kNotInitialized,
  kAlreadyInitialized,
  kNotFound,
  kIoError,
  kEngineError,
  kOutOfMemory,
  kUnsupported,
  kPermissionDenied,
};

// 错误对象：不含用户数据。
struct Error {
  ErrorCode code = ErrorCode::kOk;
  std::string message;  // 仅工程内部描述，禁止拼接用户输入

  bool ok() const { return code == ErrorCode::kOk; }
  explicit operator bool() const { return ok(); }
};

template <typename T>
class Result {
 public:
  Result(T value) : value_(std::move(value)) {}          // NOLINT
  Result(Error err) : error_(std::move(err)) {}           // NOLINT

  static Result Ok(T value) { return Result(std::move(value)); }

  static Result Fail(ErrorCode code, std::string msg) {
    return Result(Error{code, std::move(msg)});
  }

  bool ok() const { return value_.has_value(); }
  explicit operator bool() const { return ok(); }

  T& value() & { return *value_; }
  const T& value() const& { return *value_; }
  // 允许从 Result<T> 直接移出值（Create 返回不可拷贝对象时必需）。
  T&& value() && { return std::move(*value_); }

  T value_or(T fallback) const { return value_.has_value() ? *value_ : fallback; }

  const Error& error() const { return error_; }

 private:
  std::optional<T> value_;
  Error error_{};
};

template <>
class Result<void> {
 public:
  Result() = default;
  Result(Error err) : error_(std::move(err)) {}  // NOLINT

  static Result<void> Fail(ErrorCode code, std::string msg) {
    return Result<void>(Error{code, std::move(msg)});
  }
  static Result<void> Ok() { return Result<void>(); }

  bool ok() const { return error_.code == ErrorCode::kOk; }
  explicit operator bool() const { return ok(); }
  const Error& error() const { return error_; }

 private:
  Error error_{};
};

}  // namespace focus

#endif  // FOCUS_COMMON_RESULT_H_