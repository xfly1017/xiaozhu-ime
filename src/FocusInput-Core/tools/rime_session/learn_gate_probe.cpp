#include "focus_rime_session.h"

#include <iostream>
#include <string>

namespace {
int Rank(FocusRimeEngine* engine, const char* code, const char* word) {
  FocusRimeSession* session = focus_rime_session_open(engine);
  if (!session || !focus_rime_push_ascii(session, code)) return -1;
  for (int hop = 0; hop < 8; ++hop) {
    FocusRimePage page{};
    if (!focus_rime_page(session, &page)) break;
    for (int i = 0; i < page.count; ++i) {
      if (page.items[i].text && std::string(page.items[i].text) == word) {
        const int index = page.items[i].global_index;
        focus_rime_session_close(session);
        return index;
      }
    }
    break;
  }
  focus_rime_session_close(session);
  return -1;
}

void Select(FocusRimeEngine* engine, const char* code, const char* word, int host_ok) {
  FocusRimeSession* session = focus_rime_session_open(engine);
  if (!session || !focus_rime_push_ascii(session, code)) {
    std::cout << "SELECT\tfail-open\n";
    return;
  }
  FocusRimePage page{};
  focus_rime_page(session, &page);
  int index = -1;
  for (int i = 0; i < page.count; ++i) {
    if (page.items[i].text && std::string(page.items[i].text) == word) index = page.items[i].page_index;
  }
  char commit[128] = {};
  if (index < 0 || !focus_rime_select_page(session, index, commit, sizeof(commit))) {
    std::cout << "SELECT\tmissing\n";
    focus_rime_session_close(session);
    return;
  }
  const int rolled = focus_rime_host_commit(session, host_ok);
  std::cout << "SELECT\t" << commit << "\thost=" << host_ok << "\trollback_call=" << rolled
            << "\tglobal_was_page_index=" << index << "\n";
  focus_rime_session_close(session);
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  char error[256] = {};
  FocusRimeEngine* engine = focus_rime_open(argv[1], argv[2], argv[3], error, sizeof(error));
  if (!engine) {
    std::cerr << "ERROR\t" << error << "\n";
    return 1;
  }
  const int before = Rank(engine, "lve", "掠");
  std::cout << "RANK_BEFORE\t" << before << "\n";
  const int host_ok = argc >= 5 && std::string(argv[4]) == "fail" ? 0 : 1;
  Select(engine, "lve", "掠", host_ok);
  const int after = Rank(engine, "lve", "掠");
  std::cout << "RANK_AFTER\t" << after << "\n";
  focus_rime_close(engine);
  return 0;
}
