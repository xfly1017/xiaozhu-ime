/* 32-bit LoadLibrary probe for one isolated x86 bridge. No personal data. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef uint32_t (*abi_fn)(void);
typedef void *(*create_fn)(const char *, const char *, const char *);
typedef void (*destroy_fn)(void *);
typedef int (*set_fn)(void *, int);
typedef int (*type_fn)(void *, const char *);
typedef int (*clear_fn)(void *);
typedef uint64_t (*gen_fn)(void *);
typedef size_t (*count_fn)(void *);
typedef size_t (*text_fn)(void *, int, size_t, char *, size_t);
typedef size_t (*end_fn)(void *, size_t);
typedef int (*select_fn)(void *, size_t, uint64_t);
typedef int (*back_fn)(void *);
typedef size_t (*sel_fn)(void *);
typedef int (*save_fn)(void *, const char *);
typedef int (*ack_fn)(void *, int);
typedef size_t (*err_fn)(char *, size_t);
static int fail(const char *message) { printf("{\"ok\":false,\"error\":\"%s\"}\n", message); return 1; }
static char *read_text(text_fn text, void *session, int field, size_t index) {
  size_t n = text(session, field, index, NULL, 0);
  char *buffer = (char *)calloc(n + 1, 1);
  if (!buffer || !text(session, field, index, buffer, n)) return NULL;
  return buffer;
}
int main(int argc, char **argv) {
  if (argc < 5) return fail("args");
  SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS | LOAD_LIBRARY_SEARCH_USER_DIRS);
  AddDllDirectory(L"D:\\XiaozhuIME\\src\\FocusInput-Core\\build\\libime-rebuild-20261203\\windows-x86");
  AddDllDirectory(L"D:\\XiaozhuIME\\src\\FocusInput-Core\\build\\libime-rebuild-20261203\\windows-x86\\bin");
  AddDllDirectory(L"D:\\XiaozhuIME\\src\\FocusInput-Core\\build\\mature-engine-baseline\\msys2\\mingw32\\bin");
  AddDllDirectory(L"D:\\XiaozhuIME\\src\\FocusInput-Core\\build\\mature-engine-baseline\\windows-sdk-x86\\bin");
  HMODULE module = LoadLibraryExA(argv[1], NULL, LOAD_LIBRARY_SEARCH_DEFAULT_DIRS | LOAD_LIBRARY_SEARCH_USER_DIRS);
  if (!module) return fail("load");
  char loaded[MAX_PATH];
  GetModuleFileNameA(module, loaded, MAX_PATH);
  HMODULE core = GetModuleHandleA("libIMECore.dll");
  HMODULE pinyin = GetModuleHandleA("libIMEPinyin.dll");
  char core_path[MAX_PATH] = "", pinyin_path[MAX_PATH] = "";
  if (core) GetModuleFileNameA(core, core_path, MAX_PATH);
  if (pinyin) GetModuleFileNameA(pinyin, pinyin_path, MAX_PATH);
  create_fn create = (create_fn)GetProcAddress(module, "fm_create");
  destroy_fn destroy = (destroy_fn)GetProcAddress(module, "fm_destroy");
  set_fn set = (set_fn)GetProcAddress(module, "fm_set_correction");
  type_fn type = (type_fn)GetProcAddress(module, "fm_type");
  clear_fn clear = (clear_fn)GetProcAddress(module, "fm_clear");
  gen_fn generation = (gen_fn)GetProcAddress(module, "fm_generation");
  count_fn count = (count_fn)GetProcAddress(module, "fm_count");
  text_fn text = (text_fn)GetProcAddress(module, "fm_text");
  end_fn end = (end_fn)GetProcAddress(module, "fm_candidate_end");
  select_fn select = (select_fn)GetProcAddress(module, "fm_select");
  back_fn back = (back_fn)GetProcAddress(module, "fm_backspace");
  sel_fn selected = (sel_fn)GetProcAddress(module, "fm_selected_length");
  ack_fn ack = (ack_fn)GetProcAddress(module, "fm_ack_commit");
  save_fn save = (save_fn)GetProcAddress(module, "fm_save");
  if (!create || !set || !type || !text || !select || !back || !save) return fail("symbols");
  void *session = create(argv[2], argv[3], argv[4]);
  if (!session) {
    err_fn error = (err_fn)GetProcAddress(module, "fm_error");
    char message[1024] = "create";
    if (error) error(message, sizeof message);
    return fail(message[0] ? message : "create");
  }
  if (!clear(session)) return fail("clear");
  if (!set(session, 2)) return fail("profile");
  if (!type(session, "yinzhong")) return fail("type");
  int yin = -1; size_t total = count(session);
  for (size_t i = 0; i < total; ++i) {
    char *word = read_text(text, session, 3, i);
    int match = word && strcmp(word, "\xe6\xae\xb7") == 0 && end(session, i) == 3;
    free(word);
    if (match) { yin = (int)i; break; }
  }
  int selected_ok = 0, undo_ok = 0, learned = 0;
  if (yin >= 0 && select(session, (size_t)yin, generation(session)) && selected(session) == 3) {
    selected_ok = 1;
    if (back(session) && selected(session) == 0) {
      char *raw = read_text(text, session, 0, 0);
      undo_ok = raw && strcmp(raw, "yinzhong") == 0;
      free(raw);
    }
  }
  if (clear(session) && set(session, 2) && type(session, "suixizantan")) {
    size_t n = count(session);
    for (size_t i = 0; i < n; ++i) {
      char *word = read_text(text, session, 3, i);
      int match = word && strcmp(word, "\xe9\x9a\x8f\xe5\x96\x9c\xe8\xb5\x9e\xe5\x8f\xb9") == 0 && end(session, i) == 11;
      free(word);
      if (match && select(session, i, generation(session)) && ack(session, 1) && save(session, argv[4])) { learned = 1; break; }
    }
  }
  printf("{\"ok\":%s,\"loaded\":\"%s\",\"core\":\"%s\",\"pinyin\":\"%s\",\"candidates\":%zu,\"selected\":%s,\"undo\":%s,\"learned\":%s}\n",
         (yin >= 0 && selected_ok && undo_ok && learned) ? "true" : "false", loaded, core_path, pinyin_path, total,
         selected_ok ? "true" : "false", undo_ok ? "true" : "false", learned ? "true" : "false");
  destroy(session);
  return (yin >= 0 && selected_ok && undo_ok && learned) ? 0 : 1;
}
