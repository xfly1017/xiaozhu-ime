#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <string>

#include "engine/EngineAdapter.h"

// regress.cpp：把回归契约里可自动化的条目变成断言，返回失败项数量。
int RunRegression(focus::EngineAdapter& engine);

namespace {

// 以码点形式打印，避免控制台编码把中文吞掉或乱码。
std::string CodePoints(const std::wstring& text) {
  if (text.empty()) return std::string("<empty>");
  std::string out;
  char item[16] = {};
  for (wchar_t c : text) {
    sprintf_s(item, "%04X ", static_cast<unsigned>(c));
    out += item;
  }
  if (!out.empty()) out.pop_back();
  return out;
}

void TypeAscii(focus::EngineSession* session, const char* text) {
  for (const char* p = text; *p != '\0'; ++p) {
    focus::InputKey key;
    key.vkey = static_cast<unsigned>(*p - 'a' + 'A');
    key.scan_code = 0;
    session->ProcessInputKey(key);
  }
}

// 只读诊断：打印每个候选的文本与注释码点。
// 注释非空时就是界面上那个「图标」的真实来源（例如 ☯ = 整句构造候选）。
void DumpCandidates(const char* label, focus::EngineSession* session) {
  const focus::CandidateList list = session->Candidates();
  std::printf("\ninput=%s composition=[%s] candidates=%zu\n", label,
              CodePoints(session->CompositionText()).c_str(), list.size());
  size_t offset = 0;
  for (const auto& c : list.items()) {
    std::printf("  [%zu] idx=%zu text=[%s] comment=[%s]\n", offset, c.index,
                CodePoints(c.text).c_str(),
                c.comment.empty() ? "" : CodePoints(c.comment).c_str());
    ++offset;
  }
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  // ⚠️ 关闭 stdout 缓冲。探针是用来定位崩溃的，默认全缓冲时崩溃会把
  //    已经「执行过」的阶段输出一起丢掉，看起来停在很前面，误导判断。
  std::setvbuf(stdout, nullptr, _IONBF, 0);

  if (argc != 3 && argc != 4 && argc != 5 && argc != 7) {
    std::puts("usage: focus_tsf_engine_probe <shared-dir> <user-dir> [--dump | --candidates <ascii-pinyin> | --learn <ascii-pinyin> <1-based-index> <repeats>]");
    return 1;
  }

  focus::EngineConfig config;
  config.app_dir = argv[1];
  config.user_dir = argv[2];
  config.initial_schema = L"focus";
  // FOCUS_PROBE_LOG=1 打开 librime 自身日志（默认 min_log_level=3 只记 FATAL）。
  // 崩溃定位时这是唯一能看到引擎内部动作的窗口。
  config.enable_logging = ::GetEnvironmentVariableW(L"FOCUS_PROBE_LOG", nullptr, 0) > 0;
  std::printf("[stage] create\n");
  auto engine = focus::EngineAdapter::Create(config);
  if (!engine.ok()) {
    std::printf("create failed: %s\n", engine.error().message.c_str());
    return 2;
  }
  std::printf("[stage] initialize\n");
  auto initialized = engine.value().Initialize();
  if (!initialized.ok()) {
    std::printf("initialize failed: %s\n",
                initialized.error().message.c_str());
    return 3;
  }
  std::printf("[stage] deploy\n");
  auto deployed = engine.value().Deploy();
  if (!deployed.ok()) {
    std::printf("deploy failed: %s\n", deployed.error().message.c_str());
    return 4;
  }
  std::printf("[stage] create session\n");
  auto session = engine.value().CreateSession();
  if (!session.ok()) {
    std::printf("session failed: %s\n", session.error().message.c_str());
    return 5;
  }
  std::printf("[stage] session ready\n");

  if (argc == 4 && argv[3] != nullptr && wcscmp(argv[3], L"--regress") == 0) {
    const int failed = RunRegression(engine.value());
    return failed == 0 ? 0 : 9;
  }

  if ((argc == 5 && wcscmp(argv[3], L"--candidates") == 0) ||
      (argc == 7 && wcscmp(argv[3], L"--learn") == 0)) {
    std::string input;
    for (const wchar_t* p = argv[4]; *p != L'\0'; ++p) {
      if (*p < L'a' || *p > L'z') {
        std::puts("candidate probe accepts lowercase a-z only");
        return 2;
      }
      input.push_back(static_cast<char>(*p));
    }
    if (input.empty() || input.size() > 64) return 2;
    if (argc == 7) {
      const unsigned long index = std::wcstoul(argv[5], nullptr, 10);
      const unsigned long repeats = std::wcstoul(argv[6], nullptr, 10);
      if (index == 0 || index > 7 || repeats == 0 || repeats > 20) return 2;
      for (unsigned long count = 0; count < repeats; ++count) {
        auto learning = engine.value().CreateSession();
        if (!learning.ok()) return 3;
        TypeAscii(learning.value().get(), input.c_str());
        const auto selected = learning.value()->SelectCandidate(index - 1);
        if (!selected.ok() || selected.value().empty()) return 4;
      }
    }
    auto fresh = engine.value().CreateSession();
    if (!fresh.ok()) return 3;
    TypeAscii(fresh.value().get(), input.c_str());
    DumpCandidates(input.c_str(), fresh.value().get());
    return 0;
  }

  // ---- 只读诊断模式：候选明细 + 标点实际输出 ---------------------------
  if (argc == 4 && argv[3] != nullptr && wcscmp(argv[3], L"--dump") == 0) {
    const char* inputs[] = {"ni",     "nihao", "weixin", "zhongguo", "wo",
                            "shijian", "xian", "xianzai", "hao",
                            // ü 拼法回归（2026-10-26）：词典里 ü 一律写作 v
                            "lv",      "lvse",  "nv",      "nve",
                            "lve",     "jv",    "qv"};
    for (const char* input : inputs) {
      auto fresh = engine.value().CreateSession();
      if (!fresh.ok()) continue;
      TypeAscii(fresh.value().get(), input);
      DumpCandidates(input, fresh.value().get());
    }

    // 标点：中文模式下逐个按键，看引擎实际提交什么。
    // ⚠️ 必须显式给 mods：标点表里 shift 形态是独立条目（Shift+;/1/2 等），
    //    旧版只填 vkey 不给 mods，导致 ? ! : 被当成未按 Shift 的 / 1 ;，
    //    结果全是 kIgnored —— 那是探针的缺陷，不是引擎的行为。
    const struct {
      const char* name;
      unsigned vkey;
      unsigned mods;
    } puncts[] = {
        {"comma", VK_OEM_COMMA, focus::kModNone},
        {"period", VK_OEM_PERIOD, focus::kModNone},
        {"semicolon", VK_OEM_1, focus::kModNone},
        {"quote", VK_OEM_7, focus::kModNone},
        {"s-quote", VK_OEM_7, focus::kModShift},
        {"slash", VK_OEM_2, focus::kModNone},
        {"s-slash(?)", VK_OEM_2, focus::kModShift},
        {"s-1(!)", '1', focus::kModShift},
        {"s-colon(:)", VK_OEM_1, focus::kModShift},
        {"s-2(@)", '2', focus::kModShift},
        {"s-3(#)", '3', focus::kModShift},
        {"s-4($)", '4', focus::kModShift},
        {"s-6(^)", '6', focus::kModShift},
        // 2026-10-26 新增：顿号、破折号、以及归还给字符的 - = 。
        {"backslash", VK_OEM_5, focus::kModNone},
        {"s-backslash(|)", VK_OEM_5, focus::kModShift},
        {"lbracket", VK_OEM_4, focus::kModNone},
        {"rbracket", VK_OEM_6, focus::kModNone},
        {"s-comma(<)", VK_OEM_COMMA, focus::kModShift},
        {"s-period(>)", VK_OEM_PERIOD, focus::kModShift},
        {"minus(-)", VK_OEM_MINUS, focus::kModNone},
        {"s-minus(_)", VK_OEM_MINUS, focus::kModShift},
        {"equal(=)", VK_OEM_PLUS, focus::kModNone},
        {"s-equal(+)", VK_OEM_PLUS, focus::kModShift},
        {"backtick", VK_OEM_3, focus::kModNone},
        {"s-backtick(~)", VK_OEM_3, focus::kModShift},
    };
    std::printf("\n--- punctuation (chinese mode) ---\n");
    for (const auto& p : puncts) {
      auto fresh = engine.value().CreateSession();
      if (!fresh.ok()) continue;
      focus::InputKey key;
      key.vkey = p.vkey;
      key.scan_code = 0;
      key.mods = p.mods;
      const auto result = fresh.value()->ProcessInputKey(key);
      if (!result.ok()) {
        std::printf("  %-12s -> <error>\n", p.name);
        continue;
      }
      std::printf("  %-12s -> action=%u commit=[%s]\n", p.name,
                  static_cast<unsigned>(result.value().action),
                  CodePoints(result.value().commit_text).c_str());
    }

    // 成对切换：同一个会话里连按两次单引号，应依次得到 ‘ 和 ’。
    std::printf("\n--- paired quote (two presses, same session) ---\n");
    auto pair_session = engine.value().CreateSession();
    if (pair_session.ok()) {
      for (int i = 0; i < 2; ++i) {
        focus::InputKey key;
        key.vkey = VK_OEM_7;
        key.scan_code = 0;
        const auto result = pair_session.value()->ProcessInputKey(key);
        std::printf("  press %d -> action=%u commit=[%s]\n", i + 1,
                    result.ok() ? static_cast<unsigned>(result.value().action)
                                : 99u,
                    result.ok() ? CodePoints(result.value().commit_text).c_str()
                                : "<error>");
      }
    }
    return 0;
  }

  const unsigned scans[] = {0x31, 0x17, 0x23, 0x1e, 0x18};
  unsigned index = 0;
  for (const char* p = "nihao"; *p != '\0'; ++p, ++index) {
    focus::InputKey key;
    key.vkey = argc == 4 ? static_cast<unsigned>(*p - 'a' + 'A')
                        : static_cast<unsigned>(*p);
    key.scan_code = argc == 4 ? scans[index] : 0;
    const auto result = session.value()->ProcessInputKey(key);
    if (!result.ok()) {
      std::printf("key failed: %s\n", result.error().message.c_str());
      return 6;
    }
    std::printf("key=%u keysym=%u action=%u\n", index,
                focus::AnalyzeKey(key).keysym,
                static_cast<unsigned>(result.value().action));
  }
  std::printf("schema=%ls candidates=%zu composition=%d\n",
              session.value()->SchemaId().c_str(),
              session.value()->Candidates().size(),
              session.value()->has_composition() ? 1 : 0);
  if (session.value()->Candidates().empty()) return 7;
  std::printf("[stage] space commit\n");
  focus::InputKey space;
  space.vkey = VK_SPACE;
  space.scan_code = 0x39;
  const auto committed = session.value()->ProcessInputKey(space);
  const bool correct = committed.ok() &&
      committed.value().action == focus::KeyAction::kCommit &&
      committed.value().commit_text == L"\u4f60\u597d";
  std::printf("space_commit_nihao=%d\n", correct ? 1 : 0);
  return correct ? 0 : 8;
}
