#include "engine/MatureSession.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

void Check(bool value, const char* name) {
  std::cout << name << ' ' << (value ? "PASS" : "FAIL") << std::endl;
  if (!value) throw std::runtime_error(name);
}
focus::MatureCandidate Find(focus::MatureSession& session, const std::wstring& word, size_t end) {
  auto list = session.Candidates();
  Check(list.ok(), "candidate-snapshot");
  for (const auto& item : list.value()) if (item.text == word && item.end == end) return item;
  throw std::runtime_error("required candidate missing");
}
int wmain(int argc, wchar_t** argv) {
  if (argc != 4) return 2;
  try {
    auto missing = focus::MatureSession::Open(L"missing-runtime", argv[2], argv[3]);
    Check(!missing.ok(), "missing-runtime-rejected");
    auto opened = focus::MatureSession::Open(argv[1], argv[2], argv[3]);
    Check(opened.ok(), "MSVC-loads-Clang-C-ABI");
    auto session = std::move(opened).value();
    Check(session->Type("biijaoqiang").ok(), "typo-input");
    const auto old = Find(*session, L"比较强", 11);
    const auto prefix = Find(*session, L"比较", 6);
    Check(session->Select(prefix).ok() && session->SelectedLength() == 6 && !session->Complete(), "prefix-consumption");
    Check(!session->Select(old).ok(), "stale-candidate-rejected");
    Check(session->Backspace().ok() && session->SelectedLength() == 0 && session->Raw() == L"biijaoqiang", "prefix-undo");
    Check(!session->PrepareCommit().ok(), "incomplete-commit-rejected");
    Check(session->Select(Find(*session, L"比较强", 11)).ok(), "select-full");
    auto commit = session->PrepareCommit();
    Check(commit.ok() && commit.value() == L"比较强", "prepare-commit");
    Check(session->AcknowledgeCommit(false, true).ok() && session->Complete() && !session->Empty(), "failed-host-commit-preserves-composition");
    Check(session->AcknowledgeCommit(true, false).ok() && session->Empty(), "successful-host-commit-clears");
    Check(!session->AcknowledgeCommit(true, true).ok(), "duplicate-ack-rejected");
    Check(session->Type("appshang").ok(), "mixed-input");
    auto mixed = Find(*session, L"app上", 8);
    Check(mixed.mixed && session->Select(mixed).ok(), "mixed-select-mapping");
    Check(session->Backspace().ok() && session->Raw() == L"appshang", "mixed-undo");
    Check(session->Clear().ok() && session->Type("qzxv").ok(), "invalid-pinyin-input");
    auto candidates = session->Candidates();
    Check(candidates.ok(), "fallback-candidates-readable");
    bool hidden = true;
    for (const auto& item : candidates.value())
      hidden = hidden && item.text.find(L"qzxv") == std::wstring::npos && item.text.find(L"〔纠错〕") == std::wstring::npos;
    Check(hidden, "raw-and-correction-label-hidden");
    Check(session->Clear().ok() && session->Type("bijiaoqiang").ok(), "learning-input");
    Check(session->Select(Find(*session, L"比较强", 11)).ok() && session->AcknowledgeCommit(true, true).ok(), "learning-after-host-success");
    Check(std::filesystem::exists(std::filesystem::path(argv[3])/L"learning.snapshot"), "isolated-learning-saved");
    session.reset();
    auto reopened = focus::MatureSession::Open(argv[1], argv[2], argv[3]);
    Check(reopened.ok(), "learning-reopen");
    Check(reopened.value()->Type("bijiaoqiang").ok(), "reopen-input");
    Find(*reopened.value(), L"比较强", 11);
    std::cout << "ALL_WINDOWS_ADAPTER_CHECKS_PASS" << std::endl;
    return 0;
  } catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 1;
  }
}
