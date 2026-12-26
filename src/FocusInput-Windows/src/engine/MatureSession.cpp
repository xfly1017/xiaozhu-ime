#include "engine/MatureSession.h"
#include <windows.h>
#include <algorithm>
#include <filesystem>
#include <set>
#include <utility>

namespace focus {
namespace {
std::string Utf8(const std::wstring& input) {
  if (input.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input.data(),
      static_cast<int>(input.size()), nullptr, 0, nullptr, nullptr);
  if (n <= 0) return {};
  std::string out(n, '\0');
  if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input.data(),
      static_cast<int>(input.size()), out.data(), n, nullptr, nullptr)) return {};
  return out;
}
std::wstring Wide(const std::string& input) {
  if (input.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(),
      static_cast<int>(input.size()), nullptr, 0);
  if (n <= 0) return {};
  std::wstring out(n, L'\0');
  if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(),
      static_cast<int>(input.size()), out.data(), n)) return {};
  return out;
}
Result<void> Failure(const char* operation) {
  return Result<void>::Fail(ErrorCode::kEngineError, operation);
}
bool HasHan(const std::wstring& value) {
  return std::any_of(value.begin(), value.end(), [](wchar_t c) {
    return c >= 0x3400 && c <= 0x9fff;
  });
}
bool LiteralAscii(const std::wstring& value) {
  return std::any_of(value.begin(), value.end(), [](wchar_t c) {
    return c >= L'0' && c <= L'9' || c >= L'A' && c <= L'Z' || c >= L'a' && c <= L'z';
  });
}
}

struct MatureSession::Impl {
  HMODULE module = nullptr;
  void* session = nullptr;
  std::string learning;
  using Handle = void*;
  uint32_t (__cdecl* version)() = nullptr;
  Handle (__cdecl* create)(const char*, const char*, const char*) = nullptr;
  void (__cdecl* destroy)(Handle) = nullptr;
  int (__cdecl* type)(Handle, const char*) = nullptr;
  int (__cdecl* clear)(Handle) = nullptr;
  int (__cdecl* cursor)(Handle, size_t) = nullptr;
  int (__cdecl* backspace)(Handle) = nullptr;
  int (__cdecl* correction)(Handle, int) = nullptr;
  int (__cdecl* english)(Handle, const char*) = nullptr;
  uint64_t (__cdecl* generation)(Handle) = nullptr;
  size_t (__cdecl* count)(Handle) = nullptr;
  size_t (__cdecl* mixed_count)(Handle) = nullptr;
  int (__cdecl* mixed_truncated)(Handle) = nullptr;
  size_t (__cdecl* text)(Handle, int, size_t, char*, size_t) = nullptr;
  size_t (__cdecl* read)(Handle, size_t, uint64_t, size_t*, char*, size_t) = nullptr;
  size_t (__cdecl* mixed_read)(Handle, size_t, uint64_t, size_t*, char*, size_t) = nullptr;
  size_t (__cdecl* selected)(Handle) = nullptr;
  size_t (__cdecl* raw_cursor)(Handle) = nullptr;
  size_t (__cdecl* preedit_cursor)(Handle) = nullptr;
  int (__cdecl* complete)(Handle) = nullptr;
  int (__cdecl* select)(Handle, size_t, uint64_t) = nullptr;
  int (__cdecl* mixed_select)(Handle, size_t, uint64_t) = nullptr;
  int (__cdecl* ack)(Handle, int) = nullptr;
  int (__cdecl* save)(Handle, const char*) = nullptr;

  ~Impl() {
    if (session && destroy) destroy(session);
    if (module) FreeLibrary(module);
  }
  std::wstring Text(int field) const {
    const auto n = text(session, field, 0, nullptr, 0);
    if (!n || n > 1024 * 1024) return {};
    std::string value(n, '\0');
    if (text(session, field, 0, value.data(), n) != n) return {};
    value.resize(n - 1);
    return Wide(value);
  }
};

MatureSession::MatureSession() : impl_(new Impl) {}
MatureSession::~MatureSession() = default;
Result<std::unique_ptr<MatureSession>> MatureSession::Open(
    const std::wstring& runtime, const std::wstring& assets, const std::wstring& learning) {
  namespace fs = std::filesystem;
  auto value = std::unique_ptr<MatureSession>(new MatureSession);
  auto& x = *value->impl_;
  const auto binary = fs::absolute(fs::path(runtime) / L"libmature_session_bridge.dll");
  x.module = LoadLibraryExW(binary.c_str(), nullptr,
      LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
  if (!x.module) return Result<std::unique_ptr<MatureSession>>::Fail(ErrorCode::kIoError, "mature runtime load failed");
  if (!GetProcAddress(x.module, "fm_learning_merge"))
    return Result<std::unique_ptr<MatureSession>>::Fail(ErrorCode::kUnsupported, "mature learning ABI unavailable");
#define LOAD(member, symbol) \
  x.member = reinterpret_cast<decltype(x.member)>(GetProcAddress(x.module, symbol)); \
  if (!x.member) return Result<std::unique_ptr<MatureSession>>::Fail(ErrorCode::kUnsupported, "mature ABI incomplete")
  LOAD(version, "fm_abi_version"); LOAD(create, "fm_create"); LOAD(destroy, "fm_destroy");
  LOAD(type, "fm_type"); LOAD(clear, "fm_clear"); LOAD(cursor, "fm_cursor"); LOAD(backspace, "fm_backspace");
  LOAD(correction, "fm_set_correction"); LOAD(english, "fm_load_english"); LOAD(generation, "fm_generation");
  LOAD(count, "fm_count"); LOAD(mixed_count, "fm_mixed_count"); LOAD(mixed_truncated, "fm_mixed_truncated");
  LOAD(text, "fm_text"); LOAD(read, "fm_candidate_read"); LOAD(mixed_read, "fm_mixed_read");
  LOAD(selected, "fm_selected_length"); LOAD(complete, "fm_complete"); LOAD(select, "fm_select");
  LOAD(raw_cursor, "fm_raw_cursor"); LOAD(preedit_cursor, "fm_preedit_cursor");
  LOAD(mixed_select, "fm_mixed_select"); LOAD(ack, "fm_ack_commit"); LOAD(save, "fm_save");
#undef LOAD
  if (x.version() != 1) return Result<std::unique_ptr<MatureSession>>::Fail(ErrorCode::kUnsupported, "mature ABI version mismatch");
  const auto dictionary = Utf8((fs::path(assets) / L"sc.dict").wstring());
  const auto model = Utf8((fs::path(assets) / L"zh_CN.lm").wstring());
  x.learning = Utf8(learning);
  x.session = x.create(dictionary.c_str(), model.c_str(), x.learning.c_str());
  if (!x.session || !x.correction(x.session, 2))
    return Result<std::unique_ptr<MatureSession>>::Fail(ErrorCode::kEngineError, "mature initialization failed");
  const auto english = Utf8((fs::path(assets) / L"en_dict.txt").wstring());
  if (!x.english(x.session, english.c_str()))
    return Result<std::unique_ptr<MatureSession>>::Fail(ErrorCode::kIoError, "English dictionary unavailable");
  return Result<std::unique_ptr<MatureSession>>::Ok(std::move(value));
}
Result<void> MatureSession::Type(const std::string& ascii) {
  return impl_->type(impl_->session, ascii.c_str()) ? Result<void>::Ok() : Failure("input rejected");
}
Result<void> MatureSession::Clear() {
  return impl_->clear(impl_->session) ? Result<void>::Ok() : Failure("clear failed");
}
Result<void> MatureSession::MoveCursor(size_t position) {
  return impl_->cursor(impl_->session, position) ? Result<void>::Ok() : Failure("cursor failed");
}
Result<void> MatureSession::Backspace() {
  return impl_->backspace(impl_->session) ? Result<void>::Ok() : Failure("backspace failed");
}
std::wstring MatureSession::Preedit() const { return impl_->Text(1); }
std::wstring MatureSession::Raw() const { return impl_->Text(0); }
size_t MatureSession::SelectedLength() const { return impl_->selected(impl_->session); }
size_t MatureSession::RawCursor() const { return impl_->raw_cursor(impl_->session); }
size_t MatureSession::PreeditCursor() const {
  const auto preedit = Utf8(Preedit());
  const auto bytes = (std::min)(preedit.size(), impl_->preedit_cursor(impl_->session));
  return Wide(preedit.substr(0, bytes)).size();
}
bool MatureSession::Complete() const { return impl_->complete(impl_->session) != 0; }
bool MatureSession::Empty() const { return Raw().empty(); }

Result<std::vector<MatureCandidate>> MatureSession::Candidates() const {
  auto& x = *impl_;
  const auto generation = x.generation(x.session);
  std::vector<MatureCandidate> result;
  std::set<std::pair<std::wstring, size_t>> seen;
  size_t phrases = 0;
  std::string raw;
  auto append = [&](bool mixed) -> bool {
    const auto count = mixed ? x.mixed_count(x.session) : x.count(x.session);
    const auto read = mixed ? x.mixed_read : x.read;
    for (size_t i = 0; i < count; ++i) {
      size_t end = 0;
      const auto n = read(x.session, i, generation, &end, nullptr, 0);
      if (!n || n > 1024 * 1024) return false;
      raw.resize(n);
      if (read(x.session, i, generation, &end, raw.data(), n) != n) return false;
      raw.resize(n - 1);
      auto text = Wide(raw);
      if (!HasHan(text) || (!mixed && LiteralAscii(text)) || text.find(L"〔纠错〕") != std::wstring::npos) continue;
      const bool phrase = text.size() > 1;
      if (phrase && phrases == 6) continue;
      if (seen.emplace(text, end).second) {
        result.push_back({std::move(text), end, i, generation, mixed});
        if (phrase) ++phrases;
      }
    }
    return true;
  };
  // Independent mixed source is opted into only by its conservative parser.
  if (!append(true) || !append(false) || x.generation(x.session) != generation)
    return Result<std::vector<MatureCandidate>>::Fail(ErrorCode::kEngineError, "candidate snapshot changed");
  return Result<std::vector<MatureCandidate>>::Ok(std::move(result));
}
Result<void> MatureSession::Select(const MatureCandidate& candidate) {
  auto& x = *impl_;
  const int result = candidate.mixed
      ? x.mixed_select(x.session, candidate.native_index, candidate.generation)
      : x.select(x.session, candidate.native_index, candidate.generation);
  return result ? Result<void>::Ok() : Failure("candidate selection failed");
}
Result<std::wstring> MatureSession::PrepareCommit() const {
  if (!Complete()) return Result<std::wstring>::Fail(ErrorCode::kEngineError, "composition incomplete");
  return Result<std::wstring>::Ok(impl_->Text(2));
}
Result<void> MatureSession::AcknowledgeCommit(bool succeeded, bool learn) {
  if (!succeeded) return Result<void>::Ok();
  if (!impl_->ack(impl_->session, learn ? 1 : 0)) return Failure("commit acknowledgment failed");
  return learn ? Save() : Result<void>::Ok();
}
Result<void> MatureSession::Save() {
  return impl_->save(impl_->session, impl_->learning.c_str()) ? Result<void>::Ok() : Failure("learning save failed");
}
}
