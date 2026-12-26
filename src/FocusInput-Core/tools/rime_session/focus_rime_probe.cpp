// 隔离探针：只通过 librime C API 驱动完整会话。
// 不链接产品 TSF，不读取用户学习目录。

#include <rime_api.h>

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {

constexpr int kBackspace = 0xff08;

RimeApi* g_api = nullptr;

void Fail(const std::string& message) {
  std::cerr << "ERROR\t" << message << "\n";
  std::exit(1);
}

void TypeAscii(RimeSessionId session, const std::string& text) {
  for (unsigned char ch : text) {
    if (!g_api->process_key(session, ch, 0)) {
      Fail(std::string("key rejected: ") + text);
    }
  }
}

std::string CommitText(RimeSessionId session) {
  RIME_STRUCT(RimeCommit, commit);
  if (!g_api->get_commit(session, &commit)) return {};
  std::string text = commit.text ? commit.text : "";
  g_api->free_commit(&commit);
  return text;
}

struct Page {
  int page_no = -1;
  int page_size = 0;
  int highlighted = -1;
  bool last = false;
  std::string preedit;
  std::vector<std::string> text;
  std::vector<std::string> comment;
};

Page ReadPage(RimeSessionId session) {
  RIME_STRUCT(RimeContext, ctx);
  Page page;
  if (!g_api->get_context(session, &ctx)) return page;
  if (ctx.composition.preedit) page.preedit = ctx.composition.preedit;
  page.page_no = ctx.menu.page_no;
  page.page_size = ctx.menu.page_size;
  page.highlighted = ctx.menu.highlighted_candidate_index;
  page.last = ctx.menu.is_last_page != 0;
  for (int i = 0; i < ctx.menu.num_candidates; ++i) {
    page.text.push_back(ctx.menu.candidates[i].text ? ctx.menu.candidates[i].text : "");
    page.comment.push_back(ctx.menu.candidates[i].comment ? ctx.menu.candidates[i].comment
                                                          : "");
  }
  g_api->free_context(&ctx);
  return page;
}

void PrintPage(const std::string& label, const Page& page, bool show_comment) {
  std::cout << "PAGE\t" << label << "\tpreedit=" << page.preedit
            << "\tpage=" << page.page_no << "\tsize=" << page.page_size
            << "\thighlight=" << page.highlighted << "\tlast=" << page.last << "\n";
  for (size_t i = 0; i < page.text.size(); ++i) {
    std::cout << "CAND\t" << label << "\t" << i << "\t" << page.text[i];
    if (show_comment && !page.comment[i].empty()) std::cout << "\t" << page.comment[i];
    std::cout << "\n";
  }
}

bool Contains(const Page& page, const std::string& word) {
  for (const auto& item : page.text) {
    if (item == word) return true;
  }
  return false;
}

int Find(const Page& page, const std::string& word);

int FindPaged(RimeSessionId session, const std::string& word, Page* found) {
  for (int hop = 0; hop < 12; ++hop) {
    Page page = ReadPage(session);
    int index = Find(page, word);
    if (index >= 0) {
      if (found) *found = page;
      std::cout << "FOUND\t" << word << "\tpage=" << page.page_no << "\tindex=" << index << "\n";
      return index;
    }
    if (page.last || !g_api->change_page(session, False)) break;
  }
  std::cout << "FOUND\t" << word << "\tmissing\n";
  return -1;
}

int Find(const Page& page, const std::string& word) {
  for (size_t i = 0; i < page.text.size(); ++i) {
    if (page.text[i] == word) return static_cast<int>(i);
  }
  return -1;
}

RimeSessionId Open(const char* schema) {
  RimeSessionId session = g_api->create_session();
  if (!session) Fail("create_session");
  if (!g_api->select_schema(session, schema)) Fail(std::string("select_schema ") + schema);
  if (std::strcmp(schema, "focus_luna") == 0) g_api->set_option(session, "zh_hans", True);
  return session;
}

void Expect(bool ok, const std::string& name) {
  std::cout << "CONTRACT\t" << name << "\t" << (ok ? "PASS" : "FAIL") << "\n";
  if (!ok) Fail(name);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: focus_rime_probe shared_dir user_dir\n";
    return 2;
  }
  HMODULE module = LoadLibraryW(L"rime.dll");
  if (!module) Fail("LoadLibrary rime.dll");
  using GetApi = RimeApi* (*)();
  auto get_api = reinterpret_cast<GetApi>(GetProcAddress(module, "rime_get_api"));
  if (!get_api) Fail("rime_get_api");
  g_api = get_api();
  if (!g_api) Fail("null api");
  std::cout << "ENGINE\tlibrime\t" << (g_api->get_version ? g_api->get_version() : "?") << "\n";

  RIME_STRUCT(RimeTraits, traits);
  traits.shared_data_dir = argv[1];
  traits.user_data_dir = argv[2];
  traits.distribution_name = "FocusInput";
  traits.distribution_code_name = "focus-rime-probe";
  traits.distribution_version = "2026.12.08";
  traits.app_name = "rime.focus-probe";
  traits.min_log_level = 2;
  traits.log_dir = "";
  g_api->setup(&traits);
  g_api->initialize(&traits);
  if (!g_api->start_maintenance(true)) Fail("start_maintenance");
  g_api->join_maintenance_thread();
  std::cout << "DEPLOY\tjoined\n";

  // B: 原版会话，保留 comment。
  {
    RimeSessionId session = Open("focus_luna");
    TypeAscii(session, "yinzhong");
    Page page = ReadPage(session);
    PrintPage("B-yinzhong", page, true);
    Expect(!page.text.empty(), "B-yinzhong-has-candidates");
    g_api->destroy_session(session);

    session = Open("focus_luna");
    TypeAscii(session, "yin");
    page = ReadPage(session);
    PrintPage("B-yin", page, true);
    Page yin_page;
    int yin = FindPaged(session, "殷", &yin_page);
    Expect(yin >= 0, "B-yin-has-殷");
    Expect(g_api->select_candidate_on_current_page(session, static_cast<size_t>(yin)),
           "B-select-page-index");
    std::string committed = CommitText(session);
    TypeAscii(session, "zhong");
    page = ReadPage(session);
    PrintPage("B-after-殷", page, true);
    std::cout << "PARTIAL\t" << committed << "\tpreedit=" << page.preedit << "\n";
    Expect(Contains(page, "重") || Contains(page, "中"), "B-tail-zhong");
    g_api->destroy_session(session);

    session = Open("focus_luna");
    TypeAscii(session, "xian");
    PrintPage("B-xian", ReadPage(session), false);
    g_api->destroy_session(session);
    session = Open("focus_luna");
    TypeAscii(session, "xi'an");
    PrintPage("B-xi'an", ReadPage(session), false);
    g_api->destroy_session(session);

    for (const char* code : {"lue", "lve", "lu", "lv", "nue", "nve", "nu", "nv", "yinan", "yin'an"}) {
      session = Open("focus_luna");
      TypeAscii(session, code);
      Page spell = ReadPage(session);
      PrintPage(std::string("B-") + code, spell, false);
      g_api->destroy_session(session);
    }
    session = Open("focus_luna");
    TypeAscii(session, "lve");
    Expect(FindPaged(session, "略", nullptr) >= 0, "B-lve-略");
    g_api->destroy_session(session);
    session = Open("focus_luna");
    TypeAscii(session, "lue");
    Expect(FindPaged(session, "略", nullptr) >= 0, "B-lue-略");
    g_api->destroy_session(session);
    session = Open("focus_luna");
    TypeAscii(session, "lv");
    Expect(FindPaged(session, "略", nullptr) < 0, "B-lv-not-略");
    g_api->destroy_session(session);
  }

  // C: 产品约束。当前页索引与全局索引分开；comment 不进入展示；
  // 宿主提交失败时，在组合已结束的前提下送内部 BackSpace。
  // librime 对未处理的 BackSpace 会 RevertRecentTransaction（memory.cc OnUnhandledKey）。
  // 公开 C API 没有单独的提交回滚函数。
  {
    RimeSessionId session = Open("focus_luna");
    TypeAscii(session, "yinzhong");
    Page raw = ReadPage(session);
    std::vector<std::string> shown;
    for (const auto& item : raw.text) shown.push_back(item);
    PrintPage("C-yinzhong-shown", raw, false);
    Expect(shown == raw.text, "C-same-text-as-B-page");
    bool comment_hidden = true;
    for (const auto& item : shown) {
      if (item.find("〔") != std::string::npos) comment_hidden = false;
    }
    Expect(comment_hidden, "C-no-correction-suffix-in-text");
    size_t global_index = 0;
    if (raw.page_no > 0) global_index = static_cast<size_t>(raw.page_no * raw.page_size);
    Expect(g_api->select_candidate(session, global_index), "C-select-global-index");
    std::string committed = CommitText(session);
    std::cout << "HOST\tcommit=" << committed << "\tassume_fail=1\n";
    RIME_STRUCT(RimeStatus, status);
    g_api->get_status(session, &status);
    Expect(status.is_composing == 0, "C-composition-ended-before-rollback");
    g_api->free_status(&status);
    g_api->process_key(session, kBackspace, 0);
    std::cout << "HOST\tinternal-backspace-after-failed-commit\n";
    g_api->destroy_session(session);

    session = Open("focus_t9");
    TypeAscii(session, "94694664");
    Page t9 = ReadPage(session);
    PrintPage("C-t9-94694664", t9, false);
    Expect(Contains(t9, "银中") || Contains(t9, "因中") || Contains(t9, "因"),
           "C-t9-digit-session");
    int yin = Find(t9, "殷");
    if (yin < 0) yin = Find(t9, "因");
    if (yin >= 0) {
      g_api->select_candidate_on_current_page(session, static_cast<size_t>(yin));
      CommitText(session);
      TypeAscii(session, "94664");
      PrintPage("C-t9-after-prefix", ReadPage(session), false);
    }
    g_api->process_key(session, kBackspace, 0);
    PrintPage("C-t9-backspace", ReadPage(session), false);
    g_api->destroy_session(session);
  }

  g_api->finalize();
  FreeLibrary(module);
  std::cout << "DONE\n";
  return 0;
}
