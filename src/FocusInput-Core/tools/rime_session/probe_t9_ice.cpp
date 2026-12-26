#include <rime_api.h>

#include <windows.h>

#include <iostream>
#include <string>

namespace {
RimeApi* g_api = nullptr;
void Fail(const std::string& message) {
  std::cerr << "ERROR\t" << message << "\n";
  std::exit(1);
}
void Type(RimeSessionId session, const std::string& text) {
  for (unsigned char ch : text) {
    if (!g_api->process_key(session, ch, 0)) Fail(std::string("key rejected: ") + text);
  }
}
void Show(RimeSessionId session, const char* label) {
  RIME_STRUCT(RimeContext, ctx);
  if (!g_api->get_context(session, &ctx)) Fail("get_context");
  std::cout << "PAGE\t" << label << "\tpreedit="
            << (ctx.composition.preedit ? ctx.composition.preedit : "") << "\n";
  for (int i = 0; i < ctx.menu.num_candidates && i < 8; ++i) {
    std::cout << "CAND\t" << label << "\t" << i << "\t"
              << (ctx.menu.candidates[i].text ? ctx.menu.candidates[i].text : "");
    if (ctx.menu.candidates[i].comment && ctx.menu.candidates[i].comment[0])
      std::cout << "\t" << ctx.menu.candidates[i].comment;
    std::cout << "\n";
  }
  g_api->free_context(&ctx);
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  HMODULE module = LoadLibraryW(L"rime.dll");
  if (!module) Fail("LoadLibrary");
  auto get_api = reinterpret_cast<RimeApi* (*)()>(GetProcAddress(module, "rime_get_api"));
  g_api = get_api();
  RIME_STRUCT(RimeTraits, traits);
  traits.shared_data_dir = argv[1];
  traits.user_data_dir = argv[2];
  traits.distribution_name = "FocusInput";
  traits.distribution_code_name = "focus-rime-t9";
  traits.distribution_version = "2026.12.08";
  traits.app_name = "rime.focus-t9";
  traits.min_log_level = 2;
  traits.log_dir = "";
  g_api->setup(&traits);
  g_api->initialize(&traits);
  if (!g_api->start_maintenance(true)) Fail("maintenance");
  g_api->join_maintenance_thread();
  std::cout << "DEPLOY\tjoined\n";

  RimeSessionId session = g_api->create_session();
  if (!session || !g_api->select_schema(session, "focus_t9_ice")) Fail("schema");
  Type(session, "94694664");
  Show(session, "digits");
  int short_index = -1;
  for (int hop = 0; hop < 6 && short_index < 0; ++hop) {
    RIME_STRUCT(RimeContext, ctx);
    if (!g_api->get_context(session, &ctx)) break;
    for (int i = 0; i < ctx.menu.num_candidates; ++i) {
      const char* text = ctx.menu.candidates[i].text ? ctx.menu.candidates[i].text : "";
      if (std::string(text).size() == 3) {
        short_index = i;
        break;
      }
    }
    g_api->free_context(&ctx);
    if (short_index >= 0 || !g_api->change_page(session, False)) break;
  }
  std::cout << "SHORT\t" << short_index << "\n";
  size_t pick = short_index >= 0 ? static_cast<size_t>(short_index) : 0;
  if (!g_api->select_candidate_on_current_page(session, pick)) Fail("select");
  RIME_STRUCT(RimeCommit, commit);
  std::string committed;
  if (g_api->get_commit(session, &commit)) {
    committed = commit.text ? commit.text : "";
    g_api->free_commit(&commit);
  }
  std::cout << "SELECT0\t" << committed << "\n";
  Show(session, "after-select");
  g_api->process_key(session, 0xff08, 0);
  Show(session, "after-backspace");
  g_api->destroy_session(session);
  g_api->finalize();
  FreeLibrary(module);
  std::cout << "DONE\n";
  return 0;
}
