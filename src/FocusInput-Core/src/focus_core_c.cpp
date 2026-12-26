#include "focus_core_c.h"

#include <algorithm>
#include <cstring>
#include <new>
#include <sstream>
#include <string>
#include <vector>

#include "focus_core.h"

struct focus_core_handle {
  focus_core::Core core;
  focus_core::CorrectionTracker correction_tracker;
  std::vector<focus_core::Candidate> last;
  std::vector<focus_core::SegmentOption> last_segments;
};

namespace {
size_t Copy(const std::string& value, char* out, size_t capacity) {
  const size_t required = value.size() + 1;
  if (out != nullptr && capacity > 0) {
    const size_t count = std::min(value.size(), capacity - 1);
    std::memcpy(out, value.data(), count);
    out[count] = '\0';
  }
  return required;
}
}

extern "C" focus_core_handle* focus_core_create() {
  return new (std::nothrow) focus_core_handle;
}

extern "C" void focus_core_destroy(focus_core_handle* handle) {
  delete handle;
}

extern "C" int focus_core_load(focus_core_handle* handle,
                                const char* data, size_t bytes) {
  if (handle == nullptr || data == nullptr) return 0;
  std::istringstream source(std::string(data, bytes));
  return handle->core.Load(source) ? 1 : 0;
}

extern "C" void focus_core_prepare(focus_core_handle* handle) {
  if (handle != nullptr) handle->core.Prepare();
}

extern "C" int focus_core_load_context_model(focus_core_handle* handle,
                                               const char* data, size_t bytes) {
  if (handle == nullptr || data == nullptr) return 0;
  std::istringstream source(std::string(data, bytes));
  return handle->core.LoadContextModel(source) ? 1 : 0;
}

extern "C" size_t focus_core_query(focus_core_handle* handle,
                                    const char* code, size_t limit) {
  if (handle == nullptr || code == nullptr) return 0;
  handle->last = handle->core.Candidates(code, limit);
  return handle->last.size();
}

extern "C" size_t focus_core_query_mode(focus_core_handle* handle,
    const char* code, size_t limit, const char* context, int mode) {
  if (!handle || !code || (mode != 0 && mode != 1)) return 0;
  handle->last = handle->core.CandidatesForMode(code, limit, context ? context : "",
      mode == 0 ? focus_core::InputMode::FullKeyboard : focus_core::InputMode::NineKey);
  return handle->last.size();
}

extern "C" size_t focus_core_query_context(focus_core_handle* handle,
    const char* code, size_t limit, const char* context) {
  if (!handle || !code) return 0;
  handle->last = handle->core.Candidates(code, limit, context ? context : "");
  return handle->last.size();
}

extern "C" size_t focus_core_candidate_word(const focus_core_handle* handle,
                                             size_t index, char* out,
                                             size_t capacity) {
  if (handle == nullptr || index >= handle->last.size()) return 0;
  return Copy(handle->last[index].word, out, capacity);
}

extern "C" size_t focus_core_query_characters(focus_core_handle* handle,
    const char* code, size_t limit) {
  if (!handle || !code) return 0;
  handle->last = handle->core.CharacterCandidates(code, limit);
  return handle->last.size();
}
extern "C" void focus_core_correction_backspace(focus_core_handle* handle,
    const char* before, const char* after) {
  if (handle && before && after) handle->correction_tracker.Backspace(before, after);
}
extern "C" void focus_core_correction_reset(focus_core_handle* handle) {
  if (handle) handle->correction_tracker.Reset();
}
extern "C" int focus_core_correction_confirm(focus_core_handle* handle,
    const char* code, const char* word) {
  return handle && code && word &&
      (handle->correction_tracker.Confirm(handle->core, code, word) ||
       handle->core.RecordFallbackCorrection(code, word));
}
extern "C" size_t focus_core_export_corrections(const focus_core_handle* handle,
    char* out, size_t capacity) {
  return handle ? Copy(handle->core.ExportCorrections(), out, capacity) : 0;
}
extern "C" int focus_core_import_corrections(focus_core_handle* handle,
    const char* data, size_t bytes) {
  return handle && data && handle->core.ImportCorrections(std::string(data, bytes));
}

extern "C" size_t focus_core_candidate_suffix(const focus_core_handle* handle,
                                               size_t index, char* out,
                                               size_t capacity) {
  if (handle == nullptr || index >= handle->last.size()) return 0;
  return Copy(handle->last[index].suffix, out, capacity);
}

extern "C" size_t focus_core_candidate_label(const focus_core_handle* handle,
                                               size_t index, char* out,
                                               size_t capacity) {
  if (handle == nullptr || index >= handle->last.size()) return 0;
  return Copy(handle->last[index].label, out, capacity);
}

extern "C" size_t focus_core_preedit(const focus_core_handle* handle,
                                      const char* code, char* out,
                                      size_t capacity) {
  if (handle == nullptr || code == nullptr) return 0;
  return Copy(handle->core.DisplayPreedit(code), out, capacity);
}

extern "C" size_t focus_core_query_segments(focus_core_handle* handle,
                                              const char* code) {
  if (handle == nullptr || code == nullptr) return 0;
  handle->last_segments = handle->core.Segments(code);
  return handle->last_segments.size();
}

extern "C" size_t focus_core_segment_label(const focus_core_handle* handle,
                                             size_t index, char* out,
                                             size_t capacity) {
  if (handle == nullptr || index >= handle->last_segments.size()) return 0;
  return Copy(handle->last_segments[index].label, out, capacity);
}

extern "C" size_t focus_core_segment_replacement(const focus_core_handle* handle,
                                                   size_t index, char* out,
                                                   size_t capacity) {
  if (handle == nullptr || index >= handle->last_segments.size()) return 0;
  return Copy(handle->last_segments[index].replacement, out, capacity);
}

extern "C" int focus_core_set_knowledge(focus_core_handle* handle,
                                          const char* data, size_t bytes) {
  if (handle == nullptr || data == nullptr || bytes > 16 * 1024 * 1024) return 0;
  std::istringstream source(std::string(data, bytes));
  std::vector<focus_core::KnowledgeEntry> entries;
  std::string line;
  while (std::getline(source, line)) {
    if (line.empty()) continue;
    const auto tab = line.find('\t');
    if (tab == std::string::npos || tab == 0 || tab + 1 == line.size() ||
        line.find('\t', tab + 1) != std::string::npos) return 0;
    auto code = line.substr(tab + 1);
    if (!code.empty() && code.back() == '\r') code.pop_back();
    if (code.empty() || code.find_first_not_of("abcdefghijklmnopqrstuvwxyz") !=
                            std::string::npos) return 0;
    entries.push_back({line.substr(0, tab), std::move(code)});
    if (entries.size() > 100000) return 0;
  }
  handle->core.SetKnowledge(std::move(entries));
  return 1;
}

extern "C" void focus_core_record_selection(focus_core_handle* handle,
                                              const char* word) {
  if (handle != nullptr && word != nullptr) handle->core.RecordSelection(word);
}

extern "C" int focus_core_selected_count(const focus_core_handle* handle,
                                          const char* word) {
  return handle != nullptr && word != nullptr ? handle->core.SelectedCount(word) : 0;
}

extern "C" void focus_core_merge_selection_count(focus_core_handle* handle,
                                                  const char* word, int count) {
  if (handle != nullptr && word != nullptr)
    handle->core.MergeSelectionCount(word, count);
}

extern "C" void focus_core_record_phrase(focus_core_handle* handle,
                                          const char* code, const char* word) {
  if (handle != nullptr && code != nullptr && word != nullptr)
    handle->core.RecordPhrase(code, word);
}

extern "C" size_t focus_core_preferred_phrase(const focus_core_handle* handle,
                                               const char* code, char* out,
                                               size_t capacity) {
  if (handle == nullptr || code == nullptr) return 0;
  return Copy(handle->core.PreferredPhrase(code), out, capacity);
}

extern "C" size_t focus_core_export_learning(const focus_core_handle* handle,
                                              char* out, size_t capacity) {
  if (handle == nullptr) return 0;
  return Copy(handle->core.ExportLearning(), out, capacity);
}

extern "C" int focus_core_import_learning(focus_core_handle* handle,
                                           const char* data, size_t bytes) {
  if (handle == nullptr || data == nullptr) return 0;
  return handle->core.ImportLearning(std::string(data, bytes)) ? 1 : 0;
}

extern "C" void focus_core_record_candidate_choice(focus_core_handle* handle, const char* raw,
    const char* chosen, const char* const* skipped, size_t count) {
  if(!handle || !raw || !chosen || (count && !skipped) || count>512) return;
  std::vector<std::string> words;
  for(size_t i=0;i<count;++i) if(skipped[i]) words.emplace_back(skipped[i]);
  handle->core.RecordCandidateChoice(raw,chosen,words);
}
extern "C" size_t focus_core_export_candidate_feedback(const focus_core_handle* handle,char* out,size_t capacity) {
  return handle ? Copy(handle->core.ExportCandidateFeedback(),out,capacity) : 0;
}
extern "C" int focus_core_import_candidate_feedback(focus_core_handle* handle,const char* data,size_t bytes) {
  return handle && data && handle->core.ImportCandidateFeedback(std::string(data,bytes));
}
