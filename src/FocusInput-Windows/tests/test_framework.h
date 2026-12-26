// tests/test_framework.h — 极简测试框架宏
//
// G3-A1 起强化：**SKIP 与 PASS 严格分离，断言数量可统计**。
// 集成测试禁止用「fixture 创建失败就 return」的方式伪装通过。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_TESTS_TEST_FRAMEWORK_H_
#define FOCUS_TESTS_TEST_FRAMEWORK_H_

#include <cstdio>
#include <string>
#include <vector>

namespace focus_test {

struct TestCase {
  const char* suite;
  const char* name;
  void (*fn)();
  bool required;  // 必需测试：SKIP 视为整体失败
};

std::vector<TestCase>& Registry();
int& FailureCount();
int& AssertCount();
bool& CurrentFailed();
bool& CurrentSkipped();
bool& CurrentRequired();

void ReportFailure(const char* file, int line, const std::string& msg);

// 标记当前测试为 SKIP（不计入 PASS，但会体现在最终统计中）
void MarkSkipped(const char* reason);

struct Registrar {
  Registrar(const char* suite, const char* name, void (*fn)(), bool required);
};

// 普通单元测试（可跳过，不影响整体退出码）
#define TEST(suite, name)                                                \
  static void suite##_##name##_body();                                   \
  static ::focus_test::Registrar suite##_##name##_reg(                   \
      #suite, #name, &suite##_##name##_body, false);                     \
  static void suite##_##name##_body()

// 必需测试：任何 SKIP 或 0 断言都会导致整体退出码非零
#define TEST_REQUIRED(suite, name)                                       \
  static void suite##_##name##_body();                                   \
  static ::focus_test::Registrar suite##_##name##_reg(                   \
      #suite, #name, &suite##_##name##_body, true);                      \
  static void suite##_##name##_body()

// 在测试中显式跳过（记为 SKIP；必需测试中 SKIP 会使整体失败）
#define SKIP(reason)                                                     \
  do {                                                                   \
    ::focus_test::MarkSkipped(reason);                                   \
    return;                                                              \
  } while (0)

#define EXPECT_TRUE(expr)                                                \
  do {                                                                   \
    ::focus_test::AssertCount()++;                                       \
    if (!(expr)) {                                                       \
      ::focus_test::ReportFailure(__FILE__, __LINE__,                    \
                                  std::string("期望为真: ") + #expr);   \
    }                                                                    \
  } while (0)

#define EXPECT_FALSE(expr)                                               \
  do {                                                                   \
    ::focus_test::AssertCount()++;                                       \
    if ((expr)) {                                                        \
      ::focus_test::ReportFailure(__FILE__, __LINE__,                    \
                                  std::string("期望为假: ") + #expr);   \
    }                                                                    \
  } while (0)

#define EXPECT_EQ(a, b)                                                  \
  do {                                                                   \
    ::focus_test::AssertCount()++;                                       \
    auto _va = (a);                                                      \
    auto _vb = (b);                                                      \
    if (!(_va == _vb)) {                                                 \
      ::focus_test::ReportFailure(                                       \
          __FILE__, __LINE__,                                            \
          std::string("期望相等: ") + #a + " == " + #b);                \
    }                                                                    \
  } while (0)

#define EXPECT_NE(a, b)                                                  \
  do {                                                                   \
    ::focus_test::AssertCount()++;                                       \
    auto _va = (a);                                                      \
    auto _vb = (b);                                                      \
    if (_va == _vb) {                                                    \
      ::focus_test::ReportFailure(                                       \
          __FILE__, __LINE__,                                            \
          std::string("期望不等: ") + #a + " != " + #b);                \
    }                                                                    \
  } while (0)

// 断言字符串/容器非空
#define EXPECT_NOT_EMPTY(expr)                                           \
  do {                                                                   \
    ::focus_test::AssertCount()++;                                       \
    auto&& _v = (expr);                                                  \
    if (_v.empty()) {                                                    \
      ::focus_test::ReportFailure(__FILE__, __LINE__,                    \
                                  std::string("期望非空: ") + #expr);   \
    }                                                                    \
  } while (0)

}  // namespace focus_test

#endif  // FOCUS_TESTS_TEST_FRAMEWORK_H_