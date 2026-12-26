#include "engine/EngineAdapter.h"
#include "engine/MatureSession.h"
#include <windows.h>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <iomanip>

void Check(bool ok, const char* name) {
  std::cout << name << ' ' << (ok ? "PASS" : "FAIL") << std::endl;
  if (!ok) throw std::runtime_error(name);
}
void Type(focus::EngineSession& session, const std::string& raw) {
  for (unsigned char c : raw) {
    auto result = session.ProcessInputKey(focus::InputKey::FromChar(c, c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c));
    Check(result.ok() && result.value().consumed(), "character-consumed");
  }
}
size_t Find(focus::EngineSession& session, const std::wstring& text) {
  const auto candidates = session.Candidates(true);
  for (size_t i = 0; i < candidates.size(); ++i) if (candidates.At(i)->text == text) return i;
  throw std::runtime_error("required displayed candidate missing");
}
focus::KeyResult Key(focus::EngineSession& session, unsigned key) {
  auto result = session.ProcessKey(key, false, false, false);
  if (!result.ok()) throw std::runtime_error(result.error().message);
  return result.value();
}
int wmain(int argc, wchar_t** argv) {
  if (argc == 4 && std::wstring(argv[3]) == L"--pool") {
    const auto assets = std::filesystem::path(argv[1]) / L"mature";
    auto opened = focus::MatureSession::Open((assets / L"runtime").wstring(),
        (assets / L"assets").wstring(), argv[2]);
    if (!opened.ok()) return 1;
    auto session = std::move(opened).value();
    for (const auto* raw : {"dengdaiyuodianjiu", "danshihouxuanci", "fayi", "biijaoqiang", "appshang", "nihao"}) {
      if (!session->Clear().ok() || !session->Type(raw).ok()) return 1;
      const auto pool = session->Candidates();
      if (!pool.ok()) return 1;
      std::cout << raw << '\n';
      for (const auto& candidate : pool.value()) {
        for (const auto c : candidate.text)
          std::cout << std::hex << std::setw(4) << std::setfill('0') << static_cast<unsigned>(c);
        std::cout << std::dec << ':' << candidate.end << ':' << candidate.mixed << '\n';
      }
    }
    return 0;
  }
  if (argc != 3) return 2;
  try {
    focus::EngineConfig config;
    config.app_dir = argv[1];config.user_dir = argv[2];config.use_mature_core = true;
    auto opened = focus::EngineAdapter::Create(config);
    Check(opened.ok(), "adapter-created");
    auto engine = std::move(opened).value();
    Check(engine.Initialize().ok(), "adapter-initialized");
    auto created = engine.CreateSession();Check(created.ok(), "mature-session-created");
    auto session = std::move(created).value();
    for (const auto& example : {std::pair<const char*, const wchar_t*>{"lue", L"略"},
                               {"nue", L"虐"}, {"celue", L"策略"}, {"nuedai", L"虐待"}}) {
      Type(*session, example.first);
      auto selected = session->SelectCandidate(Find(*session, example.second));
      Check(selected.ok() && selected.value() == example.second, "umlaut-alias-displayed-and-selected");
      session->AcknowledgeHostCommit(true);
    }
    Type(*session, "biijaoqiang");
    auto prefix = session->SelectCandidate(Find(*session, L"比较"));
    Check(prefix.ok() && session->has_composition(), "corrected-prefix-stays-in-composition");
    Key(*session, VK_BACK);
    Check(session->CompositionText().find(L"比较") == std::wstring::npos, "backspace-reverts-prefix");
    auto chosen = session->SelectCandidate(Find(*session, L"比较强"));
    Check(chosen.ok() && chosen.value() == L"比较强" && !session->has_composition(), "full-selection-awaits-host");
    session->AcknowledgeHostCommit(false);
    Check(session->has_composition(), "failed-host-commit-keeps-state");
    Key(*session, VK_BACK);
    auto committed = Key(*session, VK_SPACE);
    Check(committed.action == focus::KeyAction::kCommit && committed.commit_text == L"比较强", "space-commits-corrected-sentence");
    session->AcknowledgeHostCommit(true);
    Check(!session->has_composition(), "host-success-clears");
    Type(*session, "appshang");
    committed = Key(*session, VK_SPACE);
    Check(committed.commit_text == L"app上", "space-commits-mixed");
    session->AcknowledgeHostCommit(true);
    Type(*session, "nihao");committed = Key(*session, VK_RETURN);
    Check(committed.commit_text == L"nihao", "return-submits-raw");
    session->AcknowledgeHostCommit(true);
    Check(Key(*session, VK_OEM_PERIOD).commit_text == L"\u3002",
          "standalone-period-is-chinese");
    Type(*session, "xiaomi");
    Check(Key(*session, VK_OEM_PERIOD).action == focus::KeyAction::kProcess &&
          session->CompositionText() == L"xiaomi." && session->Candidates(true).size() == 0,
          "period-keeps-raw-composition");
    Key(*session, VK_BACK);
    Find(*session, L"\u5c0f\u7c73");
    Key(*session, VK_OEM_PERIOD);
    Type(*session, "com");
    Check(Key(*session, VK_RETURN).commit_text == L"xiaomi.com",
          "return-submits-domain");
    session->AcknowledgeHostCommit(false);
    Check(session->CompositionText() == L"xiaomi.com" &&
          Key(*session, VK_RETURN).commit_text == L"xiaomi.com",
          "failed-domain-commit-can-retry");
    session->AcknowledgeHostCommit(true);
    Check(!session->has_composition() && !session->is_literal_composition(),
          "domain-commit-clears-composition");
    Type(*session, "nihao");
    auto punctuation = session->ProcessInputKey(focus::InputKey::FromChar(','));
    Check(punctuation.ok() && punctuation.value().commit_text == L"你好，", "punctuation-commits-composition");
    session->AcknowledgeHostCommit(true);
    Type(*session, "nihao");Key(*session, VK_LEFT);Key(*session, VK_BACK);
    Check(session->CompositionCursor() <= session->CompositionText().size(), "edited-cursor-in-bounds");
    Key(*session, VK_ESCAPE);Check(!session->has_composition(), "escape-clears");
    Type(*session, "8miao");
    Find(*session, L"8秒");
    committed = Key(*session, VK_SPACE);
    Check(committed.commit_text == L"8秒", "numeric-pinyin-retained");
    session->AcknowledgeHostCommit(true);
    Check(std::filesystem::exists(std::filesystem::path(argv[2])/L"mature-local/learning.snapshot"), "mature-learning-isolated");
    Check(!std::filesystem::exists(std::filesystem::path(argv[2])/L"learning-account-v1.tsv"), "account-learning-not-overwritten");
    session.reset();engine.Shutdown();
    std::cout << "ALL_MATURE_ENGINE_KEY_CHECKS_PASS" << std::endl;
    return 0;
  } catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;return 1;
  }
}
