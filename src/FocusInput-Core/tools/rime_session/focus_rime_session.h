// 专注输入法对 librime C API 的会话边界。
// 不暴露 librime 类型。生产构建默认不链接本文件。

#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

struct FocusRimeEngine;
struct FocusRimeSession;

typedef struct FocusRimeCandidate {
  const char* text;
  const char* comment;
  int page_index;
  int global_index;
} FocusRimeCandidate;

typedef struct FocusRimePage {
  const char* preedit;
  int page_no;
  int page_size;
  int count;
  const FocusRimeCandidate* items;
} FocusRimePage;

// shared_dir / user_dir / dll_path 为 UTF-8。schema_id 对应的方案文件必须存在。
// dll_path 指向带 t9 模块的 rime.dll。缺模块时选方案失败，调用方不得改回全拼。
FocusRimeEngine* focus_rime_open(const char* shared_dir, const char* user_dir,
                                 const char* schema_id, char* error, size_t error_size);
FocusRimeEngine* focus_rime_open_library(const char* dll_path, const char* shared_dir,
                                         const char* user_dir, const char* schema_id,
                                         char* error, size_t error_size);
void focus_rime_close(FocusRimeEngine* engine);

FocusRimeSession* focus_rime_session_open(FocusRimeEngine* engine);
void focus_rime_session_close(FocusRimeSession* session);

// 返回 0 失败。
int focus_rime_push_ascii(FocusRimeSession* session, const char* text);
int focus_rime_backspace(FocusRimeSession* session);
// backward 为 1 时向前翻页。页码没有变化则返回 0。
int focus_rime_turn_page(FocusRimeSession* session, int backward);
int focus_rime_page(FocusRimeSession* session, FocusRimePage* page);
int focus_rime_select_page(FocusRimeSession* session, int page_index, char* commit, size_t commit_size);

// 宿主提交结果。成功：保留 Rime 已经写入的用户词。
// 失败：仅当组合已经结束时发送内部 BackSpace，触发 librime
// Memory::OnUnhandledKey 里的 RevertRecentTransaction。
// 公开 C API 没有单独的提交回滚函数。组合未结束时返回 0，调用方不得当成已回滚。
int focus_rime_host_commit(FocusRimeSession* session, int succeeded);

// 1 表示仍在组合。
int focus_rime_composing(FocusRimeSession* session);

// 会话选项，名称与 librime 的 option 一致（ascii_mode、full_shape 等）。
// 返回 1 成功、0 失败。Get 读的是引擎当前值，不是本地镜像。
int focus_rime_set_option(FocusRimeSession* session, const char* name, int value);
int focus_rime_get_option(FocusRimeSession* session, const char* name);

#ifdef __cplusplus
}
#endif
