#include "focus_rime_session.h"

#include <rime_api.h>

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr int kBackspace = 0xff08;

struct CandStore {
  std::string text;
  std::string comment;
};

struct EngineState {
  HMODULE module = nullptr;
  RimeApi* api = nullptr;
  void (*flush_t9)() = nullptr;
  std::string schema;
};

struct SessionState {
  EngineState* engine = nullptr;
  RimeSessionId id = 0;
  std::string preedit;
  std::vector<CandStore> items;
  std::vector<FocusRimeCandidate> view;
  int page_no = 0;
  int page_size = 0;
  bool pending_learn_rollback = false;
};

void FlushT9(EngineState* engine) {
  if (engine && engine->flush_t9) engine->flush_t9();
}

void SetError(char* error, size_t error_size, const char* message) {
  if (!error || error_size == 0) return;
  std::snprintf(error, error_size, "%s", message);
}

bool SchemaFileMissing(const std::string& shared_dir, const std::string& schema_id) {
  std::ifstream in(shared_dir + "\\" + schema_id + ".schema.yaml");
  return !in;
}

std::wstring WidenUtf8(const char* text) {
  if (!text || !*text) return std::wstring();
  int count = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
  if (count <= 0) return std::wstring();
  std::wstring wide(static_cast<size_t>(count), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text, -1, wide.data(), count);
  if (!wide.empty() && wide.back() == L'\0') wide.pop_back();
  return wide;
}

void Refresh(SessionState* session) {
  session->items.clear();
  session->view.clear();
  session->preedit.clear();
  RIME_STRUCT(RimeContext, ctx);
  if (!session->engine->api->get_context(session->id, &ctx)) return;
  if (ctx.composition.preedit) session->preedit = ctx.composition.preedit;
  session->page_no = ctx.menu.page_no;
  session->page_size = ctx.menu.page_size > 0 ? ctx.menu.page_size : 1;
  for (int i = 0; i < ctx.menu.num_candidates; ++i) {
    CandStore item;
    item.text = ctx.menu.candidates[i].text ? ctx.menu.candidates[i].text : "";
    item.comment = ctx.menu.candidates[i].comment ? ctx.menu.candidates[i].comment : "";
    session->items.push_back(std::move(item));
  }
  session->engine->api->free_context(&ctx);
  session->view.resize(session->items.size());
  for (size_t i = 0; i < session->items.size(); ++i) {
    session->view[i].text = session->items[i].text.c_str();
    session->view[i].comment = session->items[i].comment.c_str();
    session->view[i].page_index = static_cast<int>(i);
    session->view[i].global_index =
        session->page_no * session->page_size + static_cast<int>(i);
  }
}

EngineState* AsEngine(FocusRimeEngine* engine) {
  return reinterpret_cast<EngineState*>(engine);
}
SessionState* AsSession(FocusRimeSession* session) {
  return reinterpret_cast<SessionState*>(session);
}

}  // namespace

FocusRimeEngine* focus_rime_open(const char* shared_dir, const char* user_dir,
                                 const char* schema_id, char* error, size_t error_size) {
  return focus_rime_open_library("rime.dll", shared_dir, user_dir, schema_id, error, error_size);
}

FocusRimeEngine* focus_rime_open_library(const char* dll_path, const char* shared_dir,
                                         const char* user_dir, const char* schema_id,
                                         char* error, size_t error_size) {
  if (!dll_path || !shared_dir || !user_dir || !schema_id) {
    SetError(error, error_size, "missing path");
    return nullptr;
  }
  if (SchemaFileMissing(shared_dir, schema_id)) {
    SetError(error, error_size, "schema file missing");
    return nullptr;
  }
  std::wstring library = WidenUtf8(dll_path);
  HMODULE module = LoadLibraryW(library.c_str());
  if (!module) {
    SetError(error, error_size, "rime.dll not loaded");
    return nullptr;
  }
  auto get_api = reinterpret_cast<RimeApi* (*)()>(GetProcAddress(module, "rime_get_api"));
  if (!get_api) {
    FreeLibrary(module);
    SetError(error, error_size, "rime_get_api missing");
    return nullptr;
  }
  auto* engine = new EngineState();
  engine->module = module;
  engine->api = get_api();
  engine->flush_t9 = reinterpret_cast<void (*)()>(GetProcAddress(module, "t9_flush_rime_input"));
  engine->schema = schema_id;
  RIME_STRUCT(RimeTraits, traits);
  traits.shared_data_dir = shared_dir;
  traits.user_data_dir = user_dir;
  traits.distribution_name = "FocusInput";
  traits.distribution_code_name = "focus-rime-session";
  traits.distribution_version = "2026.12.09";
  traits.app_name = "rime.focus-session";
  traits.min_log_level = 3;
  traits.log_dir = "";
  engine->api->setup(&traits);
  engine->api->initialize(&traits);
  if (!engine->api->start_maintenance(true)) {
    focus_rime_close(reinterpret_cast<FocusRimeEngine*>(engine));
    SetError(error, error_size, "deploy failed");
    return nullptr;
  }
  engine->api->join_maintenance_thread();
  return reinterpret_cast<FocusRimeEngine*>(engine);
}

void focus_rime_close(FocusRimeEngine* handle) {
  EngineState* engine = AsEngine(handle);
  if (!engine) return;
  if (engine->api) engine->api->finalize();
  if (engine->module) FreeLibrary(engine->module);
  delete engine;
}

FocusRimeSession* focus_rime_session_open(FocusRimeEngine* handle) {
  EngineState* engine = AsEngine(handle);
  if (!engine) return nullptr;
  auto* session = new SessionState();
  session->engine = engine;
  session->id = engine->api->create_session();
  if (!session->id || !engine->api->select_schema(session->id, engine->schema.c_str())) {
    delete session;
    return nullptr;
  }
  if (engine->schema == "focus_luna") engine->api->set_option(session->id, "zh_hans", True);
  return reinterpret_cast<FocusRimeSession*>(session);
}

void focus_rime_session_close(FocusRimeSession* handle) { delete AsSession(handle); }

int focus_rime_push_ascii(FocusRimeSession* handle, const char* text) {
  SessionState* session = AsSession(handle);
  if (!session || !text) return 0;
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p; ++p) {
    if (!session->engine->api->process_key(session->id, *p, 0)) return 0;
    FlushT9(session->engine);
  }
  Refresh(session);
  return 1;
}

int focus_rime_backspace(FocusRimeSession* handle) {
  SessionState* session = AsSession(handle);
  if (!session) return 0;
  if (!session->engine->api->process_key(session->id, kBackspace, 0)) return 0;
  FlushT9(session->engine);
  Refresh(session);
  return 1;
}

int focus_rime_turn_page(FocusRimeSession* handle, int backward) {
  SessionState* session = AsSession(handle);
  if (!session) return 0;
  const int before = session->page_no;
  if (!session->engine->api->change_page(session->id, backward ? True : False)) return 0;
  FlushT9(session->engine);
  Refresh(session);
  return session->page_no == before ? 0 : 1;
}

int focus_rime_page(FocusRimeSession* handle, FocusRimePage* page) {
  SessionState* session = AsSession(handle);
  if (!session || !page) return 0;
  Refresh(session);
  page->preedit = session->preedit.c_str();
  page->page_no = session->page_no;
  page->page_size = session->page_size;
  page->count = static_cast<int>(session->view.size());
  page->items = session->view.empty() ? nullptr : session->view.data();
  return 1;
}

int focus_rime_select_page(FocusRimeSession* handle, int page_index, char* commit, size_t commit_size) {
  SessionState* session = AsSession(handle);
  if (!session || page_index < 0) return 0;
  Refresh(session);
  if (page_index >= static_cast<int>(session->items.size())) return 0;
  if (!session->engine->api->select_candidate_on_current_page(session->id, static_cast<size_t>(page_index)))
    return 0;
  FlushT9(session->engine);
  RIME_STRUCT(RimeCommit, committed);
  std::string text;
  if (session->engine->api->get_commit(session->id, &committed)) {
    text = committed.text ? committed.text : "";
    session->engine->api->free_commit(&committed);
  }
  if (commit && commit_size) std::snprintf(commit, commit_size, "%s", text.c_str());
  Refresh(session);
  session->pending_learn_rollback = session->preedit.empty() && !text.empty();
  return 1;
}

int focus_rime_composing(FocusRimeSession* handle) {
  SessionState* session = AsSession(handle);
  if (!session) return 0;
  Refresh(session);
  return session->preedit.empty() ? 0 : 1;
}

int focus_rime_set_option(FocusRimeSession* handle, const char* name, int value) {
  SessionState* session = AsSession(handle);
  if (!session || !name || !*name) return 0;
  // set_option 在 C API 里没有返回值；成功与否由 get_option 回读确认。
  session->engine->api->set_option(session->id, name, value ? True : False);
  return 1;
}

int focus_rime_get_option(FocusRimeSession* handle, const char* name) {
  SessionState* session = AsSession(handle);
  if (!session || !name || !*name) return 0;
  return session->engine->api->get_option(session->id, name) ? 1 : 0;
}

int focus_rime_host_commit(FocusRimeSession* handle, int succeeded) {
  SessionState* session = AsSession(handle);
  if (!session) return 0;
  if (succeeded) {
    session->pending_learn_rollback = false;
    return 1;
  }
  if (!session->pending_learn_rollback) return 0;
  session->engine->api->process_key(session->id, kBackspace, 0);
  FlushT9(session->engine);
  session->pending_learn_rollback = false;
  Refresh(session);
  return 1;
}
