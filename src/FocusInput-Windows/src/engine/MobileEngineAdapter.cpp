#include "engine/EngineAdapter.h"
#include "engine/MatureSession.h"
#include "common/Logger.h"

#include <algorithm>
#include <limits>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

#include <windows.h>

#include "focus_core.h"

namespace focus {
namespace {

std::wstring Utf8ToWide(const std::string& text) {
  if (text.empty()) return {};
  const int count = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                          text.data(), static_cast<int>(text.size()),
                                          nullptr, 0);
  if (count <= 0) return {};
  std::wstring result(count, L'\0');
  if (::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                            static_cast<int>(text.size()), result.data(), count) != count)
    return {};
  return result;
}

std::string WideToUtf8(const std::wstring& text) {
  if (text.empty()) return {};
  const int count = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                                          text.data(), static_cast<int>(text.size()),
                                          nullptr, 0, nullptr, nullptr);
  if (count <= 0) return {};
  std::string result(count, '\0');
  if (::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                            static_cast<int>(text.size()), result.data(), count,
                            nullptr, nullptr) != count) return {};
  return result;
}

std::string MergeSelectedText(const std::string& prefix,
                              const std::string& selected) {
  if (!prefix.empty() && selected.size() > prefix.size() &&
      selected.compare(0, prefix.size(), prefix) == 0)
    return selected;
  return prefix + selected;
}

bool SaveLearning(const std::wstring& user_dir, const focus_core::Core& core) {
  namespace fs = std::filesystem;
  std::error_code error;
  fs::create_directories(user_dir, error);
  if (error) return false;
  const fs::path target = fs::path(user_dir) / L"learning-v1.tsv";
  const fs::path temporary = fs::path(user_dir) / L"learning-v1.tsv.tmp";
  {
    std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
    if (!stream) return false;
    stream << core.ExportLearning();
    if (!stream) return false;
  }
  if (!::MoveFileExW(temporary.c_str(), target.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    fs::remove(temporary, error);
    return false;
  }
  return true;
}

bool LoadKnowledge(const std::filesystem::path& path, focus_core::Core* core) {
  std::ifstream entries(path, std::ios::binary);
  if (!entries || core == nullptr) return false;
  std::vector<focus_core::KnowledgeEntry> parsed;
  std::string line;
  while (std::getline(entries, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;
    const auto tab = line.find('\t');
    if (tab == std::string::npos || tab == 0 || tab + 1 == line.size() ||
        line.find('\t', tab + 1) != std::string::npos) return false;
    const auto code = line.substr(tab + 1);
    if (code.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != std::string::npos)
      return false;
    parsed.push_back({line.substr(0, tab), code});
    if (parsed.size() > 100000) return false;
  }
  if (!entries.eof()) return false;
  core->SetKnowledge(std::move(parsed));
  return true;
}

void LoadCandidateFeedback(const std::wstring& directory, focus_core::Core& core) {
  const auto path=std::filesystem::path(directory)/L"candidate-feedback-v1.tsv";
  std::error_code error;
  if(std::filesystem::file_size(path,error)>262144 || error) return;
  std::ifstream input(path,std::ios::binary);
  if(input) core.ImportCandidateFeedback(std::string(std::istreambuf_iterator<char>{input},{}));
}

void LoadCorrections(const std::wstring& directory, focus_core::Core& core) {
  const auto path = std::filesystem::path(directory) / L"corrections-v1.tsv";
  std::error_code error;
  if (std::filesystem::file_size(path, error) > 32768 || error) return;
  std::ifstream stream(path, std::ios::binary);
  if (stream) core.ImportCorrections(std::string(std::istreambuf_iterator<char>{stream}, {}));
}

void ConfirmCorrection(const std::wstring& directory, focus_core::Core& core,
    focus_core::CorrectionTracker& tracker, const std::string& code, const std::string& word) {
  HANDLE mutex = ::CreateMutexW(nullptr, FALSE, L"Local\\FocusInputCorrectionsV1");
  if (!mutex) { tracker.Reset(); return; }
  const DWORD waited = ::WaitForSingleObject(mutex, 100);
  if (waited != WAIT_OBJECT_0 && waited != WAIT_ABANDONED) {
    ::CloseHandle(mutex); tracker.Reset(); return;
  }
  LoadCorrections(directory, core);
  if (tracker.Confirm(core, code, word) || core.RecordFallbackCorrection(code, word)) {
    const auto target = std::filesystem::path(directory) / L"corrections-v1.tsv";
    const auto temporary = std::filesystem::path(directory) / L"corrections-v1.tsv.tmp";
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
    stream << core.ExportCorrections();
    const bool saved = stream.good();
    stream.close();
    if (saved) ::MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    std::filesystem::remove(temporary, error);
  }
  ::ReleaseMutex(mutex);
  ::CloseHandle(mutex);
}

}  // namespace

struct EngineAdapter::Impl {
  EngineConfig config;
  std::shared_ptr<focus_core::Core> core;
  std::shared_ptr<focus_core::Core> local_learning;
  bool initialized = false;
};

struct EngineSession::Impl {
  std::unique_ptr<MatureSession> mature;
  bool mature_pending = false;
  bool mature_raw_commit = false;
  std::wstring literal;
  size_t literal_cursor = 0;
  mutable std::vector<MatureCandidate> mature_candidates;
  std::shared_ptr<focus_core::Core> core;
  std::shared_ptr<focus_core::Core> local_learning;
  std::wstring user_dir;
  std::filesystem::file_time_type local_write_time{};
  bool local_seen = false;
  std::filesystem::file_time_type account_write_time{};
  bool account_seen = false;
  std::filesystem::file_time_type knowledge_write_time{};
  bool knowledge_seen = false;
  ULONGLONG next_sync_check_ms = 0;
  std::string composition;
  size_t cursor = (std::numeric_limits<size_t>::max)();
  std::string selected_prefix;
  struct SelectionSnapshot {
    std::string composition;
    std::string selected_prefix;
    std::string phrase_code;
    std::string phrase_text;
  };
  std::vector<SelectionSnapshot> selection_history;
  std::string phrase_code;
  std::string phrase_text;
  bool ascii_mode = false;
  bool learning_enabled = true;
  bool record_visible_choice = false;
  std::vector<size_t> skipped_visible;
  focus_core::CorrectionTracker correction_tracker;
  bool single_quote_open = false;
  bool double_quote_open = false;
  size_t page = 0;
  bool valid = true;
};

EngineAdapter::EngineAdapter() : impl_(new Impl()) {}
EngineAdapter::~EngineAdapter() = default;
EngineAdapter::EngineAdapter(EngineAdapter&&) noexcept = default;
EngineAdapter& EngineAdapter::operator=(EngineAdapter&&) noexcept = default;

Result<EngineAdapter> EngineAdapter::Create(const EngineConfig& config) {
  if (config.app_dir.empty() || config.user_dir.empty())
    return Result<EngineAdapter>::Fail(ErrorCode::kInvalidArgument,
                                            "engine paths are required");
  EngineAdapter adapter;
  adapter.impl_->config = config;
  return Result<EngineAdapter>::Ok(std::move(adapter));
}

Result<void> EngineAdapter::Initialize() {
  if (impl_->initialized)
    return Result<void>::Fail(ErrorCode::kAlreadyInitialized, "already initialized");
  auto core = std::make_shared<focus_core::Core>();
  const auto shared = std::filesystem::path(impl_->config.app_dir);
  for (const wchar_t* name : {L"focus_aosp.dict.yaml", L"focus_general.dict.yaml",
                               L"focus_shared.dict.yaml"}) {
    std::ifstream source(shared / name, std::ios::binary);
    if (!source || !core->Load(source))
      return Result<void>::Fail(ErrorCode::kIoError, "dictionary unavailable");
  }
  core->Prepare();
  LoadCorrections(impl_->config.user_dir, *core);
  {
    std::ifstream model(shared / L"word-model.bin", std::ios::binary);
    if (!model || !core->LoadContextModel(model)) {
      std::ifstream fallback(shared / L"context-trigrams.tsv", std::ios::binary);
      if (fallback) core->LoadContextModel(fallback);
    }
  }
  auto local_learning = std::make_shared<focus_core::Core>();
  const auto learning = std::filesystem::path(impl_->config.user_dir) /
                        L"learning-v1.tsv";
  std::ifstream saved(learning, std::ios::binary);
  if (saved) {
    const std::string snapshot(std::istreambuf_iterator<char>{saved}, {});
    if (!core->ImportLearning(snapshot) || !local_learning->ImportLearning(snapshot))
      return Result<void>::Fail(ErrorCode::kIoError, "invalid learning snapshot");
  }
  const auto account_learning = std::filesystem::path(impl_->config.user_dir) /
                                L"learning-account-v1.tsv";
  std::ifstream account(account_learning, std::ios::binary);
  if (account) {
    const std::string snapshot(std::istreambuf_iterator<char>{account}, {});
    if (!core->ImportLearning(snapshot))
      return Result<void>::Fail(ErrorCode::kIoError, "invalid account learning");
  }
  const auto knowledge = std::filesystem::path(impl_->config.user_dir) / L"knowledge-v1.tsv";
  if (std::filesystem::exists(knowledge) && !LoadKnowledge(knowledge, core.get()))
    return Result<void>::Fail(ErrorCode::kIoError, "invalid knowledge index");
  impl_->core = std::move(core);
  impl_->local_learning = std::move(local_learning);
  impl_->initialized = true;
  return Result<void>::Ok();
}

void EngineAdapter::Shutdown() {
  if (impl_ && impl_->initialized && impl_->local_learning)
    SaveLearning(impl_->config.user_dir, *impl_->local_learning);
  if (impl_) {
    impl_->initialized = false;
    impl_->core.reset();
    impl_->local_learning.reset();
  }
}

bool EngineAdapter::initialized() const { return impl_ && impl_->initialized; }

Result<std::unique_ptr<EngineSession>> EngineAdapter::CreateSession() {
  if (!initialized())
    return Result<std::unique_ptr<EngineSession>>::Fail(ErrorCode::kNotInitialized,
                                                       "engine not initialized");
  auto session = std::unique_ptr<EngineSession>(new EngineSession());
  session->impl_->core = impl_->core;
  session->impl_->local_learning = impl_->local_learning;
  session->impl_->user_dir = impl_->config.user_dir;
  if (impl_->config.use_mature_core) {
    const auto root = std::filesystem::path(impl_->config.app_dir) / L"mature";
    const auto learning = std::filesystem::path(impl_->config.user_dir) / L"mature-local";
    auto mature = MatureSession::Open((root / L"runtime").wstring(),
                                     (root / L"assets").wstring(), learning.wstring());
    if (!mature.ok()) return Result<std::unique_ptr<EngineSession>>::Fail(mature.error().code, mature.error().message);
    session->impl_->mature = std::move(mature).value();
  }
  return Result<std::unique_ptr<EngineSession>>::Ok(std::move(session));
}

std::vector<SchemaInfo> EngineAdapter::AvailableSchemas() const {
  return {{L"focus", L"FocusInput"}};
}

Result<void> EngineAdapter::SelectSchema(const std::wstring& id) {
  if (id != L"focus")
    return Result<void>::Fail(ErrorCode::kNotFound, "unknown schema");
  return Result<void>::Ok();
}

Result<void> EngineAdapter::Deploy() { return Result<void>::Ok(); }
std::wstring EngineAdapter::SharedDataDir() const { return impl_->config.app_dir; }
std::wstring EngineAdapter::UserDataDir() const { return impl_->config.user_dir; }
std::string EngineAdapter::LibraryVersion() { return "focus-input-core-v1"; }
bool EngineAdapter::HasRealEngine() { return true; }

EngineSession::EngineSession() : impl_(new Impl()) {}
EngineSession::~EngineSession() = default;

Result<KeyResult> EngineSession::ProcessKey(unsigned int vkey, bool ctrl,
                                          bool shift, bool alt) {
  InputKey key;
  key.vkey = vkey;
  key.mods = (ctrl ? kModCtrl : 0) | (shift ? kModShift : 0) |
             (alt ? kModAlt : 0);
  return ProcessInputKey(key);
}

Result<KeyResult> EngineSession::ProcessInputKey(const InputKey& key) {
  if (!valid()) return Result<KeyResult>::Fail(ErrorCode::kNotInitialized,
                                                "invalid session");
  const auto analysis = AnalyzeKey(key);
  impl_->cursor = (std::min)(impl_->cursor, impl_->composition.size());
  if ((key.mods & (kModCtrl | kModAlt)) != 0 || impl_->ascii_mode)
    return Result<KeyResult>::Ok(KeyResult::Ignored());
  const auto character = analysis.codepoint;
  const bool letter = character >= 'a' && character <= 'z' || character >= 'A' && character <= 'Z';
  if (impl_->mature && impl_->composition.empty() &&
      (!impl_->mature->Empty() || letter)) {
    auto& mature = *impl_->mature;
    if (impl_->mature_pending) return Result<KeyResult>::Ok(KeyResult::Processed());
    if (is_literal_composition()) {
      auto& literal = impl_->literal;
      auto& cursor = impl_->literal_cursor;
      if (analysis.category == KeyCategory::kCancel) {
        CancelComposition();
        return Result<KeyResult>::Ok(KeyResult::Cancel());
      }
      if (analysis.category == KeyCategory::kCommit) {
        impl_->mature_pending = true;
        impl_->mature_raw_commit = true;
        return Result<KeyResult>::Ok(KeyResult::Commit(literal));
      }
      if (analysis.category == KeyCategory::kBackspace && cursor > 0) {
        literal.erase(--cursor, 1);
        if (literal.empty()) {
          CancelComposition();
          return Result<KeyResult>::Ok(KeyResult::Cancel());
        }
        if (literal == mature.Raw()) {
          mature.MoveCursor(cursor);
          literal.clear();
        }
      } else if (key.vkey == VK_LEFT && cursor > 0) {
        --cursor;
      } else if (key.vkey == VK_RIGHT && cursor < literal.size()) {
        ++cursor;
      } else if (character > ' ' && character <= '~') {
        literal.insert(cursor++, 1, static_cast<wchar_t>(character));
      }
      return Result<KeyResult>::Ok(KeyResult::Processed());
    }
    if (character == '.' && !mature.Empty() && mature.SelectedLength() == 0) {
      impl_->literal = mature.Raw();
      impl_->literal_cursor = mature.RawCursor();
      impl_->literal.insert(impl_->literal_cursor++, 1, L'.');
      impl_->page = 0;
      return Result<KeyResult>::Ok(KeyResult::Processed());
    }
    if (letter || character == '\'') {
      const auto input = mature.Type(std::string(1, static_cast<char>(character)));
      impl_->page = 0;
      return input.ok() ? Result<KeyResult>::Ok(KeyResult::Processed())
                        : Result<KeyResult>::Fail(input.error().code, input.error().message);
    }
    if (analysis.category == KeyCategory::kBackspace) {
      mature.Backspace(); impl_->page = 0;
      return Result<KeyResult>::Ok(mature.Empty() ? KeyResult::Cancel() : KeyResult::Processed());
    }
    if (analysis.category == KeyCategory::kCancel) {
      CancelComposition();return Result<KeyResult>::Ok(KeyResult::Cancel());
    }
    if (key.vkey == VK_LEFT || key.vkey == VK_RIGHT) {
      auto position = mature.RawCursor();
      if (key.vkey == VK_LEFT && position > mature.SelectedLength()) --position;
      if (key.vkey == VK_RIGHT && position < mature.Raw().size()) ++position;
      mature.MoveCursor(position);
      return Result<KeyResult>::Ok(KeyResult::Processed());
    }
    if (key.vkey == VK_RETURN) {
      impl_->mature_pending = true;impl_->mature_raw_commit = true;
      std::wstring raw = mature.Raw();
      raw.erase(std::remove(raw.begin(), raw.end(), L' '), raw.end());
      return Result<KeyResult>::Ok(KeyResult::Commit(raw));
    }
    if (analysis.category == KeyCategory::kSelectCandidate) {
      auto selected = SelectCandidateByIndex(analysis.select_display_index);
      return selected.ok() ? Result<KeyResult>::Ok(impl_->mature_pending ? KeyResult::Commit(selected.value()) : KeyResult::Processed())
                           : Result<KeyResult>::Ok(KeyResult::Processed());
    }
    if (analysis.category == KeyCategory::kCommit) {
      std::wstring completed;
      while (!mature.Empty() && !impl_->mature_pending) {
        auto selected = Commit();
        if (!selected.ok()) {
          impl_->mature_pending = true;impl_->mature_raw_commit = true;
          completed = mature.Raw();break;
        }
        if (impl_->mature_pending) completed = selected.value();
      }
      return Result<KeyResult>::Ok(KeyResult::Commit(completed));
    }
    if (analysis.category == KeyCategory::kPageDown || analysis.category == KeyCategory::kPageUp || character == '-' || character == '=') {
      const bool next = analysis.category == KeyCategory::kPageDown || character == '=';
      if (next) NextPage(); else PrevPage();
      return Result<KeyResult>::Ok(KeyResult::Processed());
    }
    // Punctuation follows the existing Windows path below, calling Commit().
  }
  if ((key.vkey == VK_LEFT || key.vkey == VK_RIGHT) && !impl_->composition.empty()) {
    if (key.vkey == VK_LEFT && impl_->cursor) --impl_->cursor;
    if (key.vkey == VK_RIGHT && impl_->cursor < impl_->composition.size()) ++impl_->cursor;
    return Result<KeyResult>::Ok(KeyResult::Processed());
  }
  const bool numeric = !impl_->composition.empty() &&
      impl_->composition.find_first_not_of("0123456789.+-*/() ") == std::string::npos;
  const bool digit = key.vkey >= '0' && key.vkey <= '9' && !(key.mods & kModShift);
  const auto symbol = analysis.codepoint;
  if ((digit && (numeric || impl_->composition.empty())) ||
      (numeric && symbol && std::string(".+-*/()").find(static_cast<char>(symbol)) != std::string::npos)) {
    if (impl_->composition.size() >= 64) return Result<KeyResult>::Ok(KeyResult::Processed());
    impl_->composition.insert(impl_->cursor++, 1, digit ? static_cast<char>(key.vkey) : static_cast<char>(symbol));
    impl_->page = 0;
    return Result<KeyResult>::Ok(KeyResult::Processed());
  }
  if (analysis.category == KeyCategory::kCharacter) {
    const auto ch = analysis.codepoint;
    if (ch >= 'a' && ch <= 'z' || ch >= 'A' && ch <= 'Z') {
      if (impl_->composition.size() >= 64)
        return Result<KeyResult>::Ok(KeyResult::Ignored());
      const bool literal = impl_->composition.empty() && ch >= 'A' && ch <= 'Z' && (key.mods & kModShift);
      impl_->composition.insert(impl_->cursor++, 1, literal ? ch : ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch);
      impl_->phrase_code.clear();
      impl_->phrase_text.clear();
      impl_->page = 0;
      return Result<KeyResult>::Ok(KeyResult::Processed());
    }
    if (ch == '\'' && !impl_->composition.empty() &&
        impl_->composition.back() != '\'') {
      impl_->composition.push_back('\'');
      impl_->phrase_code.clear();
      impl_->phrase_text.clear();
      impl_->page = 0;
      return Result<KeyResult>::Ok(KeyResult::Processed());
    }
    if ((ch == '-' || ch == '=') && !impl_->composition.empty()) {
      const bool moved = ch == '-' ? NextPage() : PrevPage();
      return Result<KeyResult>::Ok(moved ? KeyResult::Processed()
                                         : KeyResult::Ignored());
    }
    std::wstring punctuation;
    switch (ch) {
      case ',': punctuation = L"，"; break;
      case '.': punctuation = L"。"; break;
      case '?': punctuation = L"？"; break;
      case '!': punctuation = L"！"; break;
      case ':': punctuation = L"："; break;
      case ';': punctuation = L"；"; break;
      case '(': punctuation = L"（"; break;
      case ')': punctuation = L"）"; break;
      case '[': punctuation = L"【"; break;
      case ']': punctuation = L"】"; break;
      case '<': punctuation = L"《"; break;
      case '>': punctuation = L"》"; break;
      case '\\': punctuation = L"、"; break;
      case '$': punctuation = L"￥"; break;
      case '_': punctuation = L"——"; break;
      case '^': punctuation = L"……"; break;
      case '\'':
        punctuation = L"‘";
        break;
      case '"':
        punctuation = L"“";
        break;
      case '-': punctuation = L"-"; break;
      case '=': punctuation = L"="; break;
      default: break;
    }
    if (!punctuation.empty()) {
      std::wstring committed;
      while (has_composition()) {
        auto selected = Commit();
        if (!selected.ok()) {
          committed += CompositionText();
          CancelComposition();
          break;
        }
        if (!has_composition()) committed += selected.value();
      }
      return Result<KeyResult>::Ok(KeyResult::Commit(committed + punctuation));
    }
    return Result<KeyResult>::Ok(KeyResult::Ignored());
  }
  if (analysis.category == KeyCategory::kBackspace) {
    if (impl_->composition.empty()) return Result<KeyResult>::Ok(KeyResult::Ignored());
    if (!impl_->selection_history.empty()) {
      impl_->correction_tracker.Reset();
      auto previous = std::move(impl_->selection_history.back());
      impl_->selection_history.pop_back();
      impl_->composition = std::move(previous.composition);
      impl_->cursor = impl_->composition.size();
      impl_->selected_prefix = std::move(previous.selected_prefix);
      impl_->phrase_code = std::move(previous.phrase_code);
      impl_->phrase_text = std::move(previous.phrase_text);
      impl_->page = 0;
      return Result<KeyResult>::Ok(KeyResult::Processed());
    }
    const auto before = impl_->composition;
    if (impl_->cursor == 0) return Result<KeyResult>::Ok(KeyResult::Processed());
    impl_->composition.erase(--impl_->cursor, 1);
    if (impl_->learning_enabled && impl_->selected_prefix.empty())
      impl_->correction_tracker.Backspace(before, impl_->composition);
    else impl_->correction_tracker.Reset();
    impl_->phrase_code.clear();
    impl_->phrase_text.clear();
    impl_->page = 0;
    return Result<KeyResult>::Ok(impl_->composition.empty()
                                      ? KeyResult::Cancel() : KeyResult::Processed());
  }
  if (analysis.category == KeyCategory::kCancel) {
    if (impl_->composition.empty()) return Result<KeyResult>::Ok(KeyResult::Ignored());
    CancelComposition();
    return Result<KeyResult>::Ok(KeyResult::Cancel());
  }
  if (impl_->composition.empty()) return Result<KeyResult>::Ok(KeyResult::Ignored());
  if (analysis.category == KeyCategory::kPageDown ||
      analysis.category == KeyCategory::kPageUp) {
    const bool moved = analysis.category == KeyCategory::kPageDown
                           ? NextPage() : PrevPage();
    return Result<KeyResult>::Ok(moved ? KeyResult::Processed() : KeyResult::Ignored());
  }
  if (analysis.category == KeyCategory::kSelectCandidate) {
    auto selected = SelectCandidateByIndex(analysis.select_display_index);
    return selected.ok() ? Result<KeyResult>::Ok(has_composition()
        ? KeyResult::Processed() : KeyResult::Commit(selected.value()))
                         : Result<KeyResult>::Ok(KeyResult::Ignored());
  }
  if (analysis.category == KeyCategory::kCommit) {
    if (key.vkey == VK_RETURN) {
      std::wstring raw = CompositionText();
      raw.erase(std::remove(raw.begin(), raw.end(), L' '), raw.end());
      CancelComposition();
      return Result<KeyResult>::Ok(KeyResult::Commit(raw));
    }
    std::wstring completed;
    while (has_composition()) {
      auto selected = Commit();
      if (!selected.ok()) {
        completed += CompositionText();
        CancelComposition();
        break;
      }
      if (!has_composition()) completed += selected.value();
    }
    return Result<KeyResult>::Ok(KeyResult::Commit(completed));
  }
  return Result<KeyResult>::Ok(KeyResult::Ignored());
}

CandidateList EngineSession::Candidates(bool all) const {
  CandidateList list;
  if (is_literal_composition()) return list;
  if (impl_->mature && !impl_->mature->Empty() && !impl_->mature_pending) {
    auto snapshot = impl_->mature->Candidates();
    if (!snapshot.ok()) return list;
    impl_->mature_candidates = std::move(snapshot).value();
    const size_t pageSize = all ? (std::max)(size_t(1), impl_->mature_candidates.size()) : 9;
    const size_t start = all ? 0 : impl_->page * pageSize;
    std::vector<Candidate> items;
    for (size_t i = start; i < impl_->mature_candidates.size() && i < start + pageSize; ++i)
      items.push_back({impl_->mature_candidates[i].text, {}, i - start + 1});
    list.SetPage(std::move(items), all ? 0 : impl_->page, pageSize, impl_->mature_candidates.size());
    return list;
  }
  if (!valid() || impl_->composition.empty()) return list;
  const ULONGLONG now = ::GetTickCount64();
  const bool check_sync = now >= impl_->next_sync_check_ms;
  if (check_sync) impl_->next_sync_check_ms = now + 1000;
  if (check_sync) {
   LoadCorrections(impl_->user_dir, *impl_->core);
   LoadCandidateFeedback(impl_->user_dir, *impl_->core);
   const auto local_path = std::filesystem::path(impl_->user_dir) /
                           L"learning-v1.tsv";
   std::error_code local_error;
   const auto local_modified = std::filesystem::last_write_time(local_path, local_error);
   if (!local_error && (!impl_->local_seen || local_modified != impl_->local_write_time)) {
     std::ifstream local(local_path, std::ios::binary);
     const std::string snapshot(std::istreambuf_iterator<char>{local}, {});
     if (local && impl_->local_learning->ImportLearning(snapshot) &&
         impl_->core->ImportLearning(snapshot)) {
       impl_->local_write_time = local_modified;
       impl_->local_seen = true;
     }
   }
  const auto account_path = std::filesystem::path(impl_->user_dir) /
                            L"learning-account-v1.tsv";
  std::error_code account_error;
  const auto modified = std::filesystem::last_write_time(account_path, account_error);
  if (!account_error && (!impl_->account_seen || modified != impl_->account_write_time)) {
    std::ifstream account(account_path, std::ios::binary);
    const std::string snapshot(std::istreambuf_iterator<char>{account}, {});
    if (account && impl_->core->ImportLearning(snapshot)) {
      impl_->account_write_time = modified;
      impl_->account_seen = true;
    }
  }
  const auto knowledge_path = std::filesystem::path(impl_->user_dir) /
                              L"knowledge-v1.tsv";
  std::error_code knowledge_error;
  const auto knowledge_modified = std::filesystem::last_write_time(knowledge_path, knowledge_error);
  if (!knowledge_error && (!impl_->knowledge_seen ||
                           knowledge_modified != impl_->knowledge_write_time)) {
    if (LoadKnowledge(knowledge_path, impl_->core.get())) {
      impl_->knowledge_write_time = knowledge_modified;
      impl_->knowledge_seen = true;
    }
  }
  }
  const bool numeric = impl_->composition.find_first_not_of("0123456789.") == std::string::npos;
  const auto matches = impl_->core->CandidatesForMode(numeric ? "=" + impl_->composition : impl_->composition, (std::numeric_limits<size_t>::max)(), impl_->selected_prefix, focus_core::InputMode::FullKeyboard);
  const size_t page_size = all ? (std::max)(size_t(1),matches.size()) : 9;
  const size_t start = all ? 0 : impl_->page * page_size;
  std::vector<Candidate> items;
  for (size_t i = start; i < matches.size() && i < start + page_size; ++i) {
    std::string label = matches[i].label.empty() ? matches[i].word : matches[i].label;
    const std::string correction_tag = "〔纠错〕";
    const auto tag_position = label.rfind(correction_tag);
    if (tag_position != std::string::npos &&
        tag_position + correction_tag.size() == label.size()) {
      label.erase(tag_position);
    }
    items.push_back({Utf8ToWide(label),
                     {}, i - start + 1});
  }
  list.SetPage(std::move(items), all ? 0 : impl_->page, page_size, matches.size());
  return list;
}

bool EngineSession::has_composition() const {
  if (impl_->mature && !impl_->mature->Empty()) return !impl_->mature_pending;
  return valid() && !impl_->composition.empty();
}
bool EngineSession::is_literal_composition() const {
  return !impl_->literal.empty();
}
std::wstring EngineSession::CompositionText() const {
  if (is_literal_composition()) return impl_->literal;
  if (impl_->mature && !impl_->mature->Empty()) return impl_->mature->Preedit();
  return valid() ? Utf8ToWide(impl_->selected_prefix + impl_->composition)
                 : std::wstring{};
}
size_t EngineSession::CompositionCursor() const {
  if (is_literal_composition()) return impl_->literal_cursor;
  if (impl_->mature && !impl_->mature->Empty()) return impl_->mature->PreeditCursor();
  if (!valid()) return 0;
  return Utf8ToWide(impl_->selected_prefix).size() + (std::min)(impl_->cursor, impl_->composition.size());
}

void EngineSession::RecordCandidateFeedback(size_t offset, const std::vector<size_t>& skipped) {
  if (impl_->mature && !impl_->mature->Empty()) return;
  if(!has_composition() || !impl_->learning_enabled) return;
  const auto matches=impl_->core->CandidatesForMode(impl_->composition,(std::numeric_limits<size_t>::max)(),impl_->selected_prefix, focus_core::InputMode::FullKeyboard);
  if(offset>=matches.size()) return;
  std::vector<std::string> words;
  for(const auto index:skipped) if(index<offset && index<matches.size()) words.push_back(matches[index].word);
  HANDLE mutex=CreateMutexW(nullptr,FALSE,L"Local\\FocusInputCandidateFeedbackV1");
  if(!mutex) return;
  const DWORD waited=WaitForSingleObject(mutex,100);
  if(waited!=WAIT_OBJECT_0 && waited!=WAIT_ABANDONED) { CloseHandle(mutex); return; }
  LoadCandidateFeedback(impl_->user_dir,*impl_->core);
  impl_->core->RecordCandidateChoice(impl_->composition,matches[offset].word,words);
  const auto target=std::filesystem::path(impl_->user_dir)/L"candidate-feedback-v1.tsv";
  const auto temporary=target.wstring()+L".tmp";
  std::error_code error; std::filesystem::create_directories(target.parent_path(),error);
  std::ofstream output(temporary,std::ios::binary|std::ios::trunc);
  output<<impl_->core->ExportCandidateFeedback(); output.flush(); const bool good=output.good(); output.close();
  if(good) MoveFileExW(temporary.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
  ReleaseMutex(mutex); CloseHandle(mutex);
}

Result<std::wstring> EngineSession::SelectVisibleCandidate(size_t offset, const std::vector<size_t>& skipped) {
  if(!valid()) return Result<std::wstring>::Fail(ErrorCode::kNotFound,"no session");
  impl_->record_visible_choice=true; impl_->skipped_visible=skipped;
  const auto result=SelectCandidate(offset);
  impl_->record_visible_choice=false; impl_->skipped_visible.clear();
  return result;
}

Result<std::wstring> EngineSession::SelectCandidate(size_t offset) {
  if (is_literal_composition())
    return Result<std::wstring>::Fail(ErrorCode::kNotFound, "candidate unavailable");
  if (impl_->mature && !impl_->mature->Empty() && !impl_->mature_pending) {
    auto snapshot = impl_->mature->Candidates();
    if (!snapshot.ok()) return Result<std::wstring>::Fail(snapshot.error().code, snapshot.error().message);
    const auto index = impl_->page * 9 + offset;
    if (index >= snapshot.value().size()) return Result<std::wstring>::Fail(ErrorCode::kNotFound, "candidate unavailable");
    const auto chosen = snapshot.value()[index];
    auto selected = impl_->mature->Select(chosen);
    if (!selected.ok()) return Result<std::wstring>::Fail(selected.error().code, selected.error().message);
    impl_->page = 0;
    if (!impl_->mature->Complete()) return Result<std::wstring>::Ok(chosen.text);
    impl_->mature_pending = true;impl_->mature_raw_commit = false;
    return impl_->mature->PrepareCommit();
  }
  if (has_composition() && impl_->composition.find_first_not_of("0123456789.+-*/() ") == std::string::npos) {
    const auto raw = impl_->composition;
    const bool plain = raw.find_first_not_of("0123456789.") == std::string::npos;
    const auto options = impl_->core->CandidatesForMode(plain ? "=" + raw : raw, 8, {}, focus_core::InputMode::FullKeyboard);
    if (offset >= options.size()) return Result<std::wstring>::Fail(ErrorCode::kNotFound, "candidate unavailable");
    const auto text = Utf8ToWide(options[offset].word);
    CancelComposition();
    return Result<std::wstring>::Ok(text);
  }
  if (!has_composition())
    return Result<std::wstring>::Fail(ErrorCode::kNotFound, "no composition");
  const auto matches = impl_->core->CandidatesForMode(impl_->composition, (std::numeric_limits<size_t>::max)(), impl_->selected_prefix, focus_core::InputMode::FullKeyboard);
  const size_t index = impl_->page * 9 + offset;
  if (index >= matches.size())
    return Result<std::wstring>::Fail(ErrorCode::kNotFound, "candidate unavailable");
  const auto chosen = matches[index];
  if(impl_->record_visible_choice) RecordCandidateFeedback(index,impl_->skipped_visible);
  const bool completes_composition =
      chosen.suffix.empty() || chosen.suffix == impl_->composition;
  if (completes_composition && impl_->learning_enabled &&
      (impl_->selected_prefix.empty() || chosen.label.find("〔纠错〕") != std::string::npos))
    ConfirmCorrection(impl_->user_dir, *impl_->core, impl_->correction_tracker, impl_->composition, chosen.word);
  else impl_->correction_tracker.Reset();
  if (!completes_composition) {
    impl_->selection_history.push_back({impl_->composition, impl_->selected_prefix,
                                        impl_->phrase_code, impl_->phrase_text});
  }
  const bool completing_phrase = !impl_->phrase_text.empty();
  if (impl_->phrase_code.empty()) impl_->phrase_code = impl_->composition;
  impl_->phrase_text = MergeSelectedText(impl_->phrase_text, chosen.word);
  impl_->core->RecordSelection(chosen.word);
  impl_->local_learning->RecordSelection(chosen.word);
  const std::string consumed = impl_->composition.substr(
      0, impl_->composition.size() - chosen.suffix.size());
  const bool corrected = chosen.label.find("〔纠错〕") != std::string::npos;
  const bool literal_digits = consumed.find_first_of("0123456789") != std::string::npos;
  if (!corrected && !literal_digits) {
    impl_->core->RecordPhrase(consumed, chosen.word);
    impl_->local_learning->RecordPhrase(consumed, chosen.word);
  }
  impl_->composition = completes_composition ? std::string{} : chosen.suffix;
  impl_->cursor = impl_->composition.size();
  if (!impl_->composition.empty())
    impl_->selected_prefix = MergeSelectedText(impl_->selected_prefix, chosen.word);
  if (impl_->composition.empty()) {
    if (completing_phrase && !corrected && impl_->phrase_code.find_first_of("0123456789") == std::string::npos) {
      impl_->core->RecordPhrase(impl_->phrase_code, impl_->phrase_text);
      impl_->local_learning->RecordPhrase(impl_->phrase_code, impl_->phrase_text);
    }
    impl_->phrase_code.clear();
    impl_->phrase_text.clear();
    impl_->selection_history.clear();
  }
  SaveLearning(impl_->user_dir, *impl_->local_learning);
  impl_->page = 0;
  const std::string result = impl_->composition.empty()
      ? MergeSelectedText(impl_->selected_prefix, chosen.word) : chosen.word;
  if (impl_->composition.empty()) impl_->selected_prefix.clear();
  return Result<std::wstring>::Ok(Utf8ToWide(result));
}

Result<std::wstring> EngineSession::SelectCandidateByIndex(size_t display_index) {
  if (display_index == 0)
    return Result<std::wstring>::Fail(ErrorCode::kInvalidArgument, "index starts at one");
  return SelectCandidate(display_index - 1);
}

bool EngineSession::NextPage() {
  if (impl_->mature && !impl_->mature->Empty()) {
    const auto snapshot = impl_->mature->Candidates();
    if (!snapshot.ok() || (impl_->page + 1) * 9 >= snapshot.value().size()) return false;
    ++impl_->page;return true;
  }
  if (!has_composition()) return false;
  if ((impl_->page + 1) * 9 >= impl_->core->CandidatesForMode(impl_->composition, (std::numeric_limits<size_t>::max)(), impl_->selected_prefix, focus_core::InputMode::FullKeyboard).size())
    return false;
  ++impl_->page;
  return true;
}
bool EngineSession::PrevPage() {
  if (impl_->page == 0) return false;
  --impl_->page;
  return true;
}
Result<std::wstring> EngineSession::Commit() { return SelectCandidate(0); }
void EngineSession::CancelComposition() {
  if (impl_ && impl_->mature) {
    impl_->mature->Clear();impl_->mature_pending = false;impl_->mature_raw_commit = false;
    impl_->mature_candidates.clear();
    impl_->literal.clear();
  }
  if (impl_) {
    impl_->cursor = (std::numeric_limits<size_t>::max)();
    impl_->correction_tracker.Reset();
    impl_->composition.clear();
    impl_->selected_prefix.clear();
    impl_->selection_history.clear();
    impl_->phrase_code.clear();
    impl_->phrase_text.clear();
    impl_->page = 0;
  }
}
void EngineSession::SetOption(const char* name, bool value) {
  if (name != nullptr && std::string(name) == "ascii_mode") impl_->ascii_mode = value;
  if (name != nullptr && std::string(name) == "learning_enabled") {
    impl_->learning_enabled = value;
    if (!value) impl_->correction_tracker.Reset();
  }
}
bool EngineSession::GetOption(const char* name) const {
  return name != nullptr && std::string(name) == "ascii_mode" && impl_->ascii_mode;
}
bool EngineSession::valid() const { return impl_ && impl_->valid && impl_->core; }
void EngineSession::AcknowledgeHostCommit(bool succeeded) {
  if (!impl_ || !impl_->mature || !impl_->mature_pending) return;
  if (succeeded) {
    if (impl_->mature_raw_commit) {
      impl_->mature->Clear();
      impl_->literal.clear();
    }
    else if (!impl_->mature->AcknowledgeCommit(true, impl_->learning_enabled).ok())
      FOCUS_LOG_ERROR("engine", "mature commit acknowledgment or learning save failed");
  }
  impl_->mature_pending = false;impl_->mature_raw_commit = false;
  impl_->mature_candidates.clear();impl_->page = 0;
}
std::wstring EngineSession::SchemaId() const { return L"focus"; }

}  // namespace focus
