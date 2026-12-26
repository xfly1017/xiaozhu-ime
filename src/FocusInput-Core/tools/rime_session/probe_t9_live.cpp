#include "focus_rime_session.h"

#include <iostream>
#include <string>

namespace {
void Show(FocusRimeSession* session, const char* label) {
  FocusRimePage page{};
  if (!focus_rime_page(session, &page)) {
    std::cout << "PAGE\t" << label << "\tfailed\n";
    return;
  }
  std::cout << "PAGE\t" << label << "\tpreedit=" << (page.preedit ? page.preedit : "")
            << "\tcount=" << page.count << "\n";
  int limit = page.count < 8 ? page.count : 8;
  for (int i = 0; i < limit; ++i) {
    std::cout << "CAND\t" << label << "\t" << i << "\t" << (page.items[i].text ? page.items[i].text : "");
    if (page.items[i].comment && page.items[i].comment[0]) std::cout << "\t" << page.items[i].comment;
    std::cout << "\n";
  }
}
}  // namespace

// probe_t9_live.exe <rime.dll> <shared> <user>
int main(int argc, char** argv) {
  if (argc < 4) return 2;
  char error[512] = {};
  FocusRimeEngine* engine =
      focus_rime_open_library(argv[1], argv[2], argv[3], "t9", error, sizeof error);
  if (!engine) {
    std::cerr << "ERROR\topen\t" << error << "\n";
    return 1;
  }
  FocusRimeSession* session = focus_rime_session_open(engine);
  if (!session) {
    std::cerr << "ERROR\tschema\tt9\n";
    focus_rime_close(engine);
    return 1;
  }
  if (!focus_rime_push_ascii(session, "94694664")) {
    std::cerr << "ERROR\tkeys\n";
    focus_rime_session_close(session);
    focus_rime_close(engine);
    return 1;
  }
  Show(session, "digits");
  if (!focus_rime_backspace(session)) {
    std::cerr << "ERROR\tbackspace-while-composing\n";
    focus_rime_session_close(session);
    focus_rime_close(engine);
    return 1;
  }
  Show(session, "after-backspace");
  if (!focus_rime_push_ascii(session, "4")) {
    std::cerr << "ERROR\tretype\n";
    focus_rime_session_close(session);
    focus_rime_close(engine);
    return 1;
  }
  Show(session, "retyped");
  char commit[128] = {};
  if (!focus_rime_select_page(session, 0, commit, sizeof commit)) {
    std::cerr << "ERROR\tselect\n";
    focus_rime_session_close(session);
    focus_rime_close(engine);
    return 1;
  }
  std::cout << "SELECT\t" << commit << "\n";
  Show(session, "after-select");
  focus_rime_session_close(session);
  focus_rime_close(engine);
  std::cout << "DONE\n";
  return 0;
}
