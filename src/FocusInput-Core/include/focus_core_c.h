#ifndef FOCUS_INPUT_CORE_C_H_
#define FOCUS_INPUT_CORE_C_H_

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct focus_core_handle focus_core_handle;

// All text is UTF-8. Buffers are owned by the caller; a zero capacity call
// returns the required byte count including the terminating NUL.
focus_core_handle* focus_core_create(void);
void focus_core_destroy(focus_core_handle* handle);
int focus_core_load(focus_core_handle* handle, const char* data, size_t bytes);
int focus_core_load_context_model(focus_core_handle* handle, const char* data, size_t bytes);
void focus_core_prepare(focus_core_handle* handle);
// mode: 0 = full keyboard (digits are literal), 1 = nine-key encoding.
size_t focus_core_query_mode(focus_core_handle* handle, const char* code,
    size_t limit, const char* context, int mode);
size_t focus_core_query_context(focus_core_handle* handle, const char* code,
                                size_t limit, const char* context);
size_t focus_core_query(focus_core_handle* handle, const char* code,
                        size_t limit);
size_t focus_core_query_characters(focus_core_handle* handle, const char* code,
                                   size_t limit);
void focus_core_correction_backspace(focus_core_handle* handle,
                                      const char* before, const char* after);
void focus_core_record_candidate_choice(focus_core_handle* handle, const char* raw,
    const char* chosen, const char* const* skipped, size_t count);
size_t focus_core_export_candidate_feedback(const focus_core_handle* handle, char* out, size_t capacity);
int focus_core_import_candidate_feedback(focus_core_handle* handle, const char* data, size_t bytes);
void focus_core_correction_reset(focus_core_handle* handle);
int focus_core_correction_confirm(focus_core_handle* handle,
                                   const char* code, const char* word);
size_t focus_core_export_corrections(const focus_core_handle* handle,
                                     char* out, size_t capacity);
int focus_core_import_corrections(focus_core_handle* handle,
                                   const char* data, size_t bytes);
size_t focus_core_candidate_word(const focus_core_handle* handle, size_t index,
                                 char* out, size_t capacity);
size_t focus_core_candidate_suffix(const focus_core_handle* handle, size_t index,
                                   char* out, size_t capacity);
size_t focus_core_candidate_label(const focus_core_handle* handle, size_t index,
                                  char* out, size_t capacity);
size_t focus_core_preedit(const focus_core_handle* handle, const char* code,
                          char* out, size_t capacity);
size_t focus_core_query_segments(focus_core_handle* handle, const char* code);
size_t focus_core_segment_label(const focus_core_handle* handle, size_t index,
                                char* out, size_t capacity);
size_t focus_core_segment_replacement(const focus_core_handle* handle, size_t index,
                                      char* out, size_t capacity);
// UTF-8 TSV with one word and lowercase spelling per line; replaces prior set.
int focus_core_set_knowledge(focus_core_handle* handle,
                             const char* data, size_t bytes);
void focus_core_record_selection(focus_core_handle* handle, const char* word);
int focus_core_selected_count(const focus_core_handle* handle, const char* word);
void focus_core_merge_selection_count(focus_core_handle* handle,
                                      const char* word, int count);
void focus_core_record_phrase(focus_core_handle* handle,
                              const char* code, const char* word);
size_t focus_core_preferred_phrase(const focus_core_handle* handle,
                                   const char* code, char* out,
                                   size_t capacity);
size_t focus_core_export_learning(const focus_core_handle* handle,
                                  char* out, size_t capacity);
int focus_core_import_learning(focus_core_handle* handle,
                               const char* data, size_t bytes);

#ifdef __cplusplus
}
#endif

#endif
