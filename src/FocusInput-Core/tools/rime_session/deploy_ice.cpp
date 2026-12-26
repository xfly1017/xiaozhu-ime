// 只部署并试打雾凇全拼。不加载九键方案，不读用户现有学习目录。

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

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: deploy_ice shared_dir user_dir\n";
    return 2;
  }
  HMODULE module = LoadLibraryW(L"rime.dll");
  if (!module) Fail("LoadLibrary rime.dll");
  using GetApi = RimeApi* (*)();
  auto get_api = reinterpret_cast<GetApi>(GetProcAddress(module, "rime_get_api"));
  if (!get_api) Fail("rime_get_api");
  g_api = get_api();

  RIME_STRUCT(RimeTraits, traits);
  traits.shared_data_dir = argv[1];
  traits.user_data_dir = argv[2];
  traits.distribution_name = "FocusInput";
  traits.distribution_code_name = "focus-rime-ice";
  traits.distribution_version = "2026.12.08";
  traits.app_name = "rime.focus-ice";
  traits.min_log_level = 1;
  traits.log_dir = "";
  g_api->setup(&traits);
  g_api->initialize(&traits);
  if (!g_api->start_maintenance(true)) Fail("start_maintenance");
  g_api->join_maintenance_thread();
  std::cout << "DEPLOY\tjoined\t" << g_api->get_version() << "\n";

  RimeSessionId session = g_api->create_session();
  if (!session || !g_api->select_schema(session, "rime_ice")) Fail("select rime_ice");
  for (char ch : std::string("yinzhong")) {
    if (!g_api->process_key(session, static_cast<int>(ch), 0)) Fail("process_key");
  }
  RIME_STRUCT(RimeContext, ctx);
  if (!g_api->get_context(session, &ctx)) Fail("get_context");
  std::cout << "PREEDIT\t" << (ctx.composition.preedit ? ctx.composition.preedit : "") << "\n";
  for (int i = 0; i < ctx.menu.num_candidates; ++i) {
    std::cout << "CAND\t" << i << "\t" << (ctx.menu.candidates[i].text ? ctx.menu.candidates[i].text : "")
              << "\n";
  }
  g_api->free_context(&ctx);
  g_api->destroy_session(session);
  g_api->finalize();
  FreeLibrary(module);
  std::cout << "DONE\n";
  return 0;
}
