// tools/tsf-engine-probe/regress.cpp — 输入行为回归探针（只读诊断）
//
// 目的：把 ZhuLife/docs/input-regression-contract.md 里 Windows 侧可自动化的
// 条目（URL-01、SHIFT-01 的引擎侧、CAND-01 的序号/翻页、SYNC-01 的本机学习）
// 变成可复现的断言，而不是靠人工描述。
//
// 只驱动 EngineSession，不注册 TSF、不写注册表、不碰正式用户目录。
// 隔离：调用方必须传独立的 user 目录；本文件不删除任何文件。
//
// 输出一行一条：CHECK <名称> result=PASS|FAIL expected=<..> actual=<..>
// 中文一律按码点打印，避免控制台编码吞字。

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "engine/EngineAdapter.h"

namespace {

int g_failed = 0;
int g_total = 0;

std::string Hex(const std::wstring& text) {
  if (text.empty()) return "<empty>";
  std::string out;
  char item[16] = {};
  for (wchar_t c : text) {
    sprintf_s(item, "%04X ", static_cast<unsigned>(c));
    out += item;
  }
  out.pop_back();
  return out;
}

std::string Utf8(const std::wstring& text) {
  if (text.empty()) return std::string();
  const int size = ::WideCharToMultiByte(CP_UTF8, 0, text.data(),
                                         static_cast<int>(text.size()), nullptr,
                                         0, nullptr, nullptr);
  if (size <= 0) return std::string();
  std::string out(static_cast<size_t>(size), '\0');
  ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                        out.data(), size, nullptr, nullptr);
  return out;
}

void Check(const char* name, bool pass, const std::string& expected,
           const std::string& actual) {
  ++g_total;
  if (!pass) ++g_failed;
  std::printf("CHECK %-32s result=%s expected=%s actual=%s\n", name,
              pass ? "PASS" : "FAIL", expected.c_str(), actual.c_str());
}

unsigned VkeyFor(char ch) {
  if (ch >= 'a' && ch <= 'z') return static_cast<unsigned>(ch - 'a' + 'A');
  if (ch >= 'A' && ch <= 'Z') return static_cast<unsigned>(ch);
  if (ch >= '0' && ch <= '9') return static_cast<unsigned>(ch);
  switch (ch) {
    case '.': return VK_OEM_PERIOD;
    case '/': return VK_OEM_2;
    case '\'': return VK_OEM_7;
    case '-': return VK_OEM_MINUS;
    default: return 0;
  }
}

// 按字符输入。返回 false 表示某个键没被引擎接受（探针自身的输入错误）。
bool Type(focus::EngineSession* session, const std::string& text) {
  for (char ch : text) {
    const unsigned vkey = VkeyFor(ch);
    if (vkey == 0) return false;
    focus::InputKey key;
    key.vkey = vkey;
    key.scan_code = 0;
    const auto result = session->ProcessInputKey(key);
    if (!result.ok()) return false;
  }
  return true;
}

focus::KeyResult Press(focus::EngineSession* session, unsigned vkey,
                       uint32_t mods = 0) {
  focus::InputKey key;
  key.vkey = vkey;
  key.scan_code = 0;
  key.mods = mods;
  const auto result = session->ProcessInputKey(key);
  if (!result.ok()) {
    focus::KeyResult failed;
    failed.action = focus::KeyAction::kError;
    failed.error_message = result.error().message;
    return failed;
  }
  return result.value();
}

std::wstring Composition(focus::EngineSession* session) {
  return session->CompositionText();
}

// 引擎的预编辑按音节插了普通空格（xiao mi）。显示可以带空格，
// 但「原样提交」比的是去掉空格后的串，比较时统一压掉。
std::wstring Compact(std::wstring text) {
  text.erase(std::remove(text.begin(), text.end(), L' '), text.end());
  return text;
}

// 跨页找目标候选，返回全局 0-based 序号；找不到返回 -1。
// 结束时把页码复位到 0。
int FindGlobalRank(focus::EngineSession* session, const std::wstring& target) {
  const focus::CandidateList first = session->Candidates();
  const size_t page_size = first.page_size();
  int rank = 0;
  for (int page = 0; page < 64; ++page) {
    const focus::CandidateList list = session->Candidates();
    for (const auto& item : list.items()) {
      if (item.text == target) {
        while (session->PrevPage()) {
        }
        return rank;
      }
      ++rank;
    }
    if (!session->NextPage()) break;
  }
  while (session->PrevPage()) {
  }
  (void)page_size;
  return -1;
}

}  // namespace

// 返回失败项数量（0 = 全部通过）。
int RunRegression(focus::EngineAdapter& engine) {
  const std::wstring kNiHao = L"\u4f60\u597d";     // 你好
  const std::wstring kNi = L"\u4f60";              // 你
  const std::wstring kNiAlt = L"\u5c3c";           // 尼
  const std::wstring kLve = L"\u63a0";             // 掠
  const std::wstring kPeriod = L"\u3002";          // 。

  // ---- 1. 回车提交原码（去普通空格）-------------------------------
  {
    auto s = engine.CreateSession();
    Type(s.value().get(), "nihao");
    const auto result = Press(s.value().get(), VK_RETURN);
    Check("enter-commits-raw-code",
          result.action == focus::KeyAction::kCommit && result.commit_text == L"nihao" &&
              !s.value()->has_composition(),
          "kCommit nihao, no composition",
          std::string(result.action == focus::KeyAction::kCommit ? "kCommit " : "action=") +
              Hex(result.commit_text) + " composing=" +
              (s.value()->has_composition() ? "1" : "0"));
  }

  // ---- 2. 空格选择候选（不是提交原码）-----------------------------
  {
    auto s = engine.CreateSession();
    Type(s.value().get(), "nihao");
    const auto result = Press(s.value().get(), VK_SPACE);
    Check("space-selects-candidate",
          result.action == focus::KeyAction::kCommit && result.commit_text == kNiHao,
          "kCommit 你好", Hex(result.commit_text));
  }

  // ---- 3. 空组合句点输出「。」-------------------------------------
  {
    auto s = engine.CreateSession();
    const auto result = Press(s.value().get(), VK_OEM_PERIOD);
    Check("period-empty-dot",
          result.action == focus::KeyAction::kCommit && result.commit_text == kPeriod,
          "kCommit 。", Hex(result.commit_text));
  }

  // ---- 4. 未选词拼音里按句点保留原文：xiaomi.com ------------------
  {
    auto s = engine.CreateSession();
    Type(s.value().get(), "xiaomi");
    Press(s.value().get(), VK_OEM_PERIOD);
    Type(s.value().get(), "com");
    const std::wstring shown = Composition(s.value().get());
    const auto result = Press(s.value().get(), VK_RETURN);
    Check("url-dot-literal",
          Compact(shown) == L"xiaomi.com" &&
              result.action == focus::KeyAction::kCommit &&
              result.commit_text == L"xiaomi.com",
          "composition xiaomi.com, kCommit xiaomi.com",
          Hex(shown) + " / " + Hex(result.commit_text));
  }

  // ---- 5. 网址含斜杠与数字：xiaomi.cn/1 --------------------------
  {
    auto s = engine.CreateSession();
    Type(s.value().get(), "xiaomi");
    Press(s.value().get(), VK_OEM_PERIOD);
    Type(s.value().get(), "cn");
    Press(s.value().get(), VK_OEM_2);
    Type(s.value().get(), "1");
    const std::wstring shown = Composition(s.value().get());
    const auto result = Press(s.value().get(), VK_RETURN);
    Check("url-slash-digit",
          Compact(shown) == L"xiaomi.cn/1" &&
              result.action == focus::KeyAction::kCommit &&
              result.commit_text == L"xiaomi.cn/1",
          "composition+commit xiaomi.cn/1",
          Hex(shown) + " / " + Hex(result.commit_text));
  }

  // ---- 6. 原文里退格删回拼音，候选恢复 ----------------------------
  {
    auto s = engine.CreateSession();
    Type(s.value().get(), "xiaomi");
    Press(s.value().get(), VK_OEM_PERIOD);
    Press(s.value().get(), VK_BACK);
    const std::wstring shown = Composition(s.value().get());
    const size_t candidates = s.value()->Candidates().size();
    Check("literal-backspace-restores",
          Compact(shown) == L"xiaomi" && candidates > 0,
          "composition xiaomi with candidates",
          Hex(shown) + " candidates=" + std::to_string(candidates));
  }

  // ---- 7. 空组合数字直通（引擎不吃）-------------------------------
  {
    auto s = engine.CreateSession();
    const auto result = Press(s.value().get(), '5');
    Check("digit-empty-passthrough",
          result.action == focus::KeyAction::kIgnored && !s.value()->has_composition(),
          "kIgnored, no composition",
          "action=" + std::to_string(static_cast<int>(result.action)) +
              " composing=" + (s.value()->has_composition() ? "1" : "0"));
  }

  // ---- 8. 展示序号 → 候选映射（1-based）--------------------------
  {
    auto s = engine.CreateSession();
    Type(s.value().get(), "ni");
    const auto selected = s.value()->SelectCandidateByIndex(2);
    Check("display-index-two-is-ni-alt",
          selected.ok() && selected.value() == kNiAlt, Hex(kNiAlt),
          selected.ok() ? Hex(selected.value()) : std::string("<error>"));
  }

  // ---- 9. 翻页与末页 ---------------------------------------------
  {
    auto s = engine.CreateSession();
    Type(s.value().get(), "ni");
    const size_t first_page = s.value()->Candidates().page();
    const bool forward = s.value()->NextPage();
    const size_t second_page = s.value()->Candidates().page();
    int pages = 1;
    while (s.value()->NextPage() && pages < 64) ++pages;
    const bool beyond_last = s.value()->NextPage();
    const bool back = s.value()->PrevPage();
    Check("paging-forward-back",
          first_page == 0 && forward && second_page == 1 && !beyond_last && back,
          "page 0->1, stop at last, prev works",
          "forward=" + std::to_string(forward) + " page=" +
              std::to_string(second_page) + " beyond_last=" +
              std::to_string(beyond_last) + " prev=" + std::to_string(back));
  }

  // ---- 10. 分段消费：选单字后组合留在原处 ------------------------
  {
    auto s = engine.CreateSession();
    Type(s.value().get(), "nihao");
    int rank = FindGlobalRank(s.value().get(), kNi);
    bool selected_ok = false;
    if (rank >= 0) {
      selected_ok = s.value()->SelectCandidate(static_cast<size_t>(rank)).ok();
    }
    const bool still = s.value()->has_composition();
    const std::wstring rest = Composition(s.value().get());
    const size_t candidates = s.value()->Candidates().size();
    const auto tail = Press(s.value().get(), VK_SPACE);
    Check("partial-selection-keeps-composition",
          selected_ok && still && candidates > 0 &&
              tail.action == focus::KeyAction::kCommit && !tail.commit_text.empty(),
          "composition kept, tail committed",
          "selected=" + std::to_string(selected_ok) + " rest=" + Hex(rest) +
              " candidates=" + std::to_string(candidates) + " tail=" +
              Hex(tail.commit_text));
  }

  // ---- 11. Esc 清理组合 ------------------------------------------
  {
    auto s = engine.CreateSession();
    Type(s.value().get(), "nihao");
    const auto result = Press(s.value().get(), VK_ESCAPE);
    Check("escape-clears",
          result.action == focus::KeyAction::kCancel && !s.value()->has_composition(),
          "kCancel, no composition",
          "action=" + std::to_string(static_cast<int>(result.action)) +
              " composing=" + (s.value()->has_composition() ? "1" : "0"));
  }

  // ---- 12. 选项读写不是空实现 ------------------------------------
  {
    auto s = engine.CreateSession();
    s.value()->SetOption("ascii_mode", true);
    const bool on = s.value()->GetOption("ascii_mode");
    s.value()->SetOption("ascii_mode", false);
    const bool off = s.value()->GetOption("ascii_mode");
    Check("option-ascii-roundtrip", on && !off, "true then false",
          std::string("on=") + (on ? "1" : "0") + " off=" + (off ? "1" : "0"));
  }

  // ---- 13. 本机学习：成功一次排名前移，失败提交不留下学习 --------
  {
    // 基线排名
    int base_rank = -1;
    {
      auto s = engine.CreateSession();
      Type(s.value().get(), "lve");
      base_rank = FindGlobalRank(s.value().get(), kLve);
    }
    // 成功提交一次
    bool learned_ok = false;
    {
      auto s = engine.CreateSession();
      Type(s.value().get(), "lve");
      const int rank = FindGlobalRank(s.value().get(), kLve);
      if (rank >= 0) {
        const auto selected = s.value()->SelectCandidate(static_cast<size_t>(rank));
        learned_ok = selected.ok();
        s.value()->AcknowledgeHostCommit(true);
      }
    }
    int after_success = -1;
    {
      auto s = engine.CreateSession();
      Type(s.value().get(), "lve");
      after_success = FindGlobalRank(s.value().get(), kLve);
    }
    // 失败提交一次：应回滚，不留学习
    {
      auto s = engine.CreateSession();
      Type(s.value().get(), "lve");
      const int rank = FindGlobalRank(s.value().get(), kLve);
      if (rank >= 0) {
        s.value()->SelectCandidate(static_cast<size_t>(rank));
        s.value()->AcknowledgeHostCommit(false);
      }
    }
    int after_failure = -1;
    {
      auto s = engine.CreateSession();
      Type(s.value().get(), "lve");
      after_failure = FindGlobalRank(s.value().get(), kLve);
    }
    Check("learning-success-moves-rank",
          learned_ok && after_success >= 0 && after_success < base_rank,
          "rank decreases", "base=" + std::to_string(base_rank) +
                                " success=" + std::to_string(after_success));
    Check("learning-failed-commit-rolls-back", after_failure == after_success,
          "rank unchanged after failed commit",
          "success=" + std::to_string(after_success) +
              " failure=" + std::to_string(after_failure));
  }

  // ---- 14. 宿主提交失败后组合重建，可重试 ------------------------
  {
    auto s = engine.CreateSession();
    Type(s.value().get(), "nihao");
    // 必须选整词，组合才会结束；选单字只是分段消费，没有提交可失败。
    int rank = FindGlobalRank(s.value().get(), kNiHao);
    bool selected_ok = false;
    if (rank >= 0) selected_ok = s.value()->SelectCandidate(static_cast<size_t>(rank)).ok();
    const bool composed_before = s.value()->has_composition();
    s.value()->AcknowledgeHostCommit(false);  // 宿主写文档失败
    const bool rebuilt = s.value()->has_composition();
    const size_t candidates = s.value()->Candidates().size();
    const auto retry = Press(s.value().get(), VK_SPACE);
    Check("failed-commit-restores-composition",
          selected_ok && !composed_before && rebuilt && candidates > 0 &&
              retry.action == focus::KeyAction::kCommit &&
              !retry.commit_text.empty() && !s.value()->has_composition(),
          "composition rebuilt, retry commits",
          std::string("selected=") + (selected_ok ? "1" : "0") +
              " ended=" + (composed_before ? "0" : "1") +
              " rebuilt=" + (rebuilt ? "1" : "0") +
              " candidates=" + std::to_string(candidates) + " retry=" +
              Hex(retry.commit_text));
  }

  std::printf("\nREGRESS total=%d failed=%d\n", g_total, g_failed);
  return g_failed;
}
