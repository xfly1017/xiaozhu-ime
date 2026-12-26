#ifndef MATURE_SESSION_BRIDGE_H
#define MATURE_SESSION_BRIDGE_H
#include <stddef.h>
#include <stdint.h>
#ifdef _WIN32
#define FM_API __declspec(dllexport)
#else
#define FM_API
#endif
#ifdef __cplusplus
extern "C" {
#endif
typedef struct fm_session fm_session;
FM_API uint32_t fm_abi_version(void);
FM_API fm_session* fm_create(const char* dictionary, const char* model, const char* user_directory);
FM_API void fm_destroy(fm_session* session);
// Errors are thread-local; successful calls clear the previous error.
FM_API size_t fm_error(char* output, size_t capacity);
FM_API int fm_type(fm_session* session, const char* ascii);
FM_API int fm_clear(fm_session* session);
// Empty compositions only: 0 default, 1 original libime Qwerty profile.
FM_API int fm_set_correction(fm_session* session, int profile);
FM_API int fm_cursor(fm_session* session, size_t position);
FM_API int fm_backspace(fm_session* session);
FM_API uint64_t fm_generation(fm_session* session);
FM_API size_t fm_count(fm_session* session);
// field: 0 raw input, 1 preedit, 2 selected sentence, 3 candidate text.
// Returns required UTF-8 byte capacity including NUL. Zero denotes error.
FM_API size_t fm_text(fm_session* session, int field, size_t index, char* output, size_t capacity);
FM_API size_t fm_candidate_end(fm_session* session, size_t index);
// Read text and consumption atomically. Rejects stale generations.
// Returns required capacity including NUL; zero denotes error.
FM_API size_t fm_candidate_read(fm_session* session, size_t index, uint64_t generation,
                               size_t* end, char* output, size_t capacity);
FM_API size_t fm_selected_length(fm_session* session);
FM_API size_t fm_raw_cursor(fm_session* session);
FM_API size_t fm_preedit_cursor(fm_session* session);
FM_API int fm_select(fm_session* session, size_t index, uint64_t generation);
FM_API int fm_complete(fm_session* session);
// Call only after successful host commit; zero disables learning for this commit.
FM_API int fm_ack_commit(fm_session* session, int allow_learning);
FM_API int fm_save(fm_session* session, const char* user_directory);
// Opt-in diagnostic mixed-input source; does not reorder fm_count candidates.
FM_API int fm_load_english(fm_session* session, const char* frequency_dictionary);
FM_API size_t fm_mixed_count(fm_session* session);
FM_API int fm_mixed_truncated(fm_session* session);
FM_API size_t fm_mixed_read(fm_session* session, size_t index, uint64_t generation,
                           size_t* end, char* output, size_t capacity);
FM_API size_t fm_mixed_span_count(fm_session* session, size_t index, uint64_t generation);
FM_API size_t fm_mixed_span(fm_session* session, size_t index, size_t span,
                           uint64_t generation, size_t* begin, size_t* end, int* english,
                           char* output, size_t capacity);
FM_API int fm_mixed_select(fm_session* session, size_t index, uint64_t generation);
FM_API int fm_mixed_select_prefix(fm_session* session, size_t index, size_t span_count,
                                  uint64_t generation);
// Offline diagnostics only; empty composition required for search configuration.
FM_API int fm_debug_search(fm_session* session, size_t nbest, size_t beam, size_t frame);
FM_API size_t fm_debug_candidate(fm_session* session, size_t index, uint64_t generation,
                                 char* output, size_t capacity);
#ifdef __cplusplus
}
#endif
#endif
