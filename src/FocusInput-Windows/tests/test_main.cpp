// tests/test_main.cpp — 测试框架实现与 runner
//
// G3-A1 关键：**SKIP 不计入 PASS；必需测试未执行断言 → 整体失败**。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include "tests/test_framework.h"

#include <cstring>
#include <vector>

namespace focus_test {

std::vector<TestCase>& Registry() {
  static std::vector<TestCase> r;
  return r;
}

int& FailureCount() {
  static int n = 0;
  return n;
}

int& AssertCount() {
  static int n = 0;
  return n;
}

bool& CurrentFailed() {
  static bool b = false;
  return b;
}

bool& CurrentSkipped() {
  static bool b = false;
  return b;
}

bool& CurrentRequired() {
  static bool b = false;
  return b;
}

Registrar::Registrar(const char* suite, const char* name, void (*fn)(),
                     bool required) {
  Registry().push_back({suite, name, fn, required});
}

void ReportFailure(const char* file, int line, const std::string& msg) {
  CurrentFailed() = true;
  FailureCount()++;
  std::printf("    FAIL  %s:%d\n          %s\n", file, line, msg.c_str());
}

void MarkSkipped(const char* reason) {
  CurrentSkipped() = true;
  std::printf("    SKIP  %s\n", reason ? reason : "(未说明原因)");
}

}  // namespace focus_test

int main(int argc, char** argv) {
  const char* filter = (argc > 1) ? argv[1] : nullptr;

  int total = 0, passed = 0, failed = 0, skipped = 0;
  int zero_assert_tests = 0;   // 未执行任何断言的测试数
  int failed_required = 0, skipped_required = 0, zero_assert_required = 0;

  std::printf("==============================================\n");
  std::printf(" FocusInput-Windows tests\n");
  std::printf("==============================================\n");

  for (const auto& tc : focus_test::Registry()) {
    const std::string full = std::string(tc.suite) + "." + tc.name;
    if (filter != nullptr && full.find(filter) == std::string::npos) {
      continue;
    }

    ++total;
    focus_test::CurrentFailed() = false;
    focus_test::CurrentSkipped() = false;
    focus_test::CurrentRequired() = tc.required;

    const int before = focus_test::AssertCount();
    tc.fn();
    const int ran = focus_test::AssertCount() - before;

    if (focus_test::CurrentSkipped()) {
      ++skipped;
      if (tc.required) ++skipped_required;
      std::printf("[ SKIP ] %s%s (断言 %d)\n", full.c_str(),
                  tc.required ? " [必需]" : "", ran);
    } else if (focus_test::CurrentFailed()) {
      ++failed;
      if (tc.required) ++failed_required;
      std::printf("[ FAIL ] %s%s (断言 %d)\n", full.c_str(),
                  tc.required ? " [必需]" : "", ran);
    } else {
      if (ran == 0) {
        // 没跑断言却「通过」——这是典型的假通过，必须暴露。
        ++zero_assert_tests;
        if (tc.required) ++zero_assert_required;
        std::printf("[ NOASSERT] %s%s (0 断言，视为失败)\n", full.c_str(),
                    tc.required ? " [必需]" : "");
      } else {
        ++passed;
        std::printf("[ PASS ] %s (断言 %d)\n", full.c_str(), ran);
      }
    }
  }

  std::printf("----------------------------------------------\n");
  std::printf("总测试   : %d\n", total);
  std::printf("PASS     : %d\n", passed);
  std::printf("FAIL     : %d\n", failed);
  std::printf("SKIP     : %d\n", skipped);
  std::printf("0 断言   : %d\n", zero_assert_tests);
  std::printf("断言总数 : %d\n", focus_test::AssertCount());
  std::printf("----------------------------------------------\n");

  bool bad = false;
  if (failed > 0) {
    std::printf("[判定] 存在 FAILED 测试 → 不通过\n");
    bad = true;
  }
  if (skipped_required > 0) {
    std::printf("[判定] %d 项必需测试被跳过 → 不通过\n", skipped_required);
    bad = true;
  }
  if (zero_assert_required > 0) {
    std::printf("[判定] %d 项必需测试未执行断言 → 不通过（假通过防护）\n",
                zero_assert_required);
    bad = true;
  }
  if (zero_assert_tests > 0) {
    std::printf("[警告] %d 项非必需测试也未执行断言\n", zero_assert_tests);
  }

  if (!bad) {
    std::printf("[判定] 全部通过\n");
  }
  return bad ? 1 : 0;
}