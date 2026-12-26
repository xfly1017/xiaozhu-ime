#include "engine/EngineAdapter.h"

#include "focus_rime_session.h"
#include "input/InputKey.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>

namespace focus {
namespace {

std::wstring Utf8ToWide(const std::string& text) {
  if (text.empty()) return {};
  const int count = ::MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                          static_cast<int>(text.size()), nullptr, 0);
  if (count <= 0) return {};
  std::wstring result(static_cast<size_t>(count), L'\0');
  ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                        result.data(), count);
  return result;
}

std::string WideToUtf8(const std::wstring& text) {
  if (text.empty()) return {};
  const int count = ::WideCharToMultiByte(CP_UTF8, 0, text.data(),
                                          static_cast<int>(text.size()), nullptr, 0,
                                          nullptr, nullptr);
  if (count <= 0) return {};
  std::string result(static_cast<size_t>(count), '\0');
  ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                        result.data(), count, nullptr, nullptr);
  return result;
}

std::wstring ChinesePunctuation(uint32_t codepoint) {
  switch (codepoint) {
    case ',': return L"，";
    case '.': return L"。";
    case '?': return L"？";
    case '!': return L"！";
    case ':': return L"：";
    case ';': return L"；";
    case '(': return L"（";
    case ')': return L"）";
    case '[': return L"【";
    case ']': return L"】";
    case '<': return L"《";
    case '>': return L"》";
    case '\\': return L"、";
    case '$': return L"￥";
    case '_': return L"——";
    case '^': return L"……";
    case '\'': return L"‘";
    case '"': return L"“";
    case '-': return L"-";
    case '=': return L"=";
    default: return {};
  }
}

std::string OneAscii(uint32_t codepoint) {
  if (codepoint >= 'a' && codepoint <= 'z') return std::string(1, static_cast<char>(codepoint));
  if (codepoint >= 'A' && codepoint <= 'Z') return std::string(1, static_cast<char>(codepoint + ('a' - 'A')));
  if (codepoint >= '0' && codepoint <= '9') return std::string(1, static_cast<char>(codepoint));
  if (codepoint == '\'') return "'";
  return {};
}

// 原文组合只接受「拼音字符」：字母、数字、空格、撇号。
// 已经选出汉字的分段组合（预编辑里出现「你hao」这类）不算未选词拼音，
// 不能把句点变成原文入口，否则会把已选的字一起塞回文档。
bool IsPinyinOnly(const std::wstring& text) {
  if (text.empty()) return false;
  for (wchar_t ch : text) {
    const bool ascii_letter = (ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z');
    const bool digit = ch >= L'0' && ch <= L'9';
    if (!ascii_letter && !digit && ch != L' ' && ch != L'\'') return false;
  }
  return true;
}

std::wstring StripSpaces(std::wstring text) {
  text.erase(std::remove(text.begin(), text.end(), L' '), text.end());
  return text;
}

}  // namespace

struct EngineAdapter::Impl {
  EngineConfig config;
  FocusRimeEngine* engine = nullptr;
  std::string schema = "t9";
  bool initialized = false;
};

struct EngineSession::Impl {
  EngineAdapter::Impl* engine = nullptr;
  FocusRimeSession* session = nullptr;
  bool valid = false;
  bool digits_are_input = true;
  // 原文组合（网址、邮箱等）：非空时预编辑与上屏都用这份文本，
  // 引擎侧组合保持不动，退格删回原始拼音即可恢复候选。
  std::wstring literal;
  std::wstring literal_base;
  size_t literal_cursor = 0;
  // 会话选项的本地镜像。librime 的选项写在 Context 里，读回来要再问引擎；
  // 这里存一份，GetOption 不必依赖引擎是否仍然有效。
  std::map<std::string, bool> options;
  // 最近一次上屏所用的原码。宿主提交失败时用它把组合重新建起来，
  // 让用户能重试；librime 在选词时就写学习，没有单独的提交确认。
  std::wstring pending_raw;
};

EngineAdapter::EngineAdapter() : impl_(new Impl()) {}
EngineAdapter::~EngineAdapter() = default;
EngineAdapter::EngineAdapter(EngineAdapter&&) noexcept = default;
EngineAdapter& EngineAdapter::operator=(EngineAdapter&&) noexcept = default;

Result<EngineAdapter> EngineAdapter::Create(const EngineConfig& config) {
  EngineAdapter adapter;
  adapter.impl_->config = config;
  std::string schema = config.initial_schema.empty() ? "rime_ice" : WideToUtf8(config.initial_schema);
  if (schema == "focus") schema = "rime_ice";
  adapter.impl_->schema = schema;
  return Result<EngineAdapter>::Ok(std::move(adapter));
}

Result<void> EngineAdapter::Initialize() {
  if (impl_->initialized) return Result<void>::Fail(ErrorCode::kAlreadyInitialized, "already initialized");
  std::wstring shared_wide = impl_->config.app_dir;
  const auto bundled = std::filesystem::path(impl_->config.app_dir).parent_path() / L"rime";
  if (std::filesystem::exists(bundled / L"rime_ice.schema.yaml")) shared_wide = bundled.wstring();
  const std::string shared = WideToUtf8(shared_wide);
  const std::string user = WideToUtf8(impl_->config.user_dir);
  std::wstring library_wide = impl_->config.app_dir + L"\\rime.dll";
  if (::GetFileAttributesW(library_wide.c_str()) == INVALID_FILE_ATTRIBUTES) {
    library_wide = (std::filesystem::path(impl_->config.app_dir).parent_path().parent_path() / L"rime.dll").wstring();
  }
  const std::string library = WideToUtf8(library_wide);
  char error[512] = {};
  impl_->engine = focus_rime_open_library(library.c_str(), shared.c_str(), user.c_str(),
                                          impl_->schema.c_str(), error, sizeof error);
  if (!impl_->engine) return Result<void>::Fail(ErrorCode::kEngineError, error[0] ? error : "rime open failed");
  impl_->initialized = true;
  return Result<void>::Ok();
}

void EngineAdapter::Shutdown() {
  if (impl_->engine) focus_rime_close(impl_->engine);
  impl_->engine = nullptr;
  impl_->initialized = false;
}

bool EngineAdapter::initialized() const { return impl_ && impl_->initialized; }

Result<std::unique_ptr<EngineSession>> EngineAdapter::CreateSession() {
  if (!initialized()) return Result<std::unique_ptr<EngineSession>>::Fail(ErrorCode::kNotInitialized, "engine not initialized");
  auto session = std::unique_ptr<EngineSession>(new EngineSession());
  session->impl_->engine = impl_.get();
  session->impl_->session = focus_rime_session_open(impl_->engine);
  session->impl_->digits_are_input = impl_->schema == "t9";
  if (!session->impl_->session) {
    return Result<std::unique_ptr<EngineSession>>::Fail(ErrorCode::kEngineError, "schema rejected");
  }
  session->impl_->valid = true;
  return Result<std::unique_ptr<EngineSession>>::Ok(std::move(session));
}

std::vector<SchemaInfo> EngineAdapter::AvailableSchemas() const {
  SchemaInfo info;
  info.id = Utf8ToWide(impl_->schema);
  info.name = info.id;
  return {info};
}

Result<void> EngineAdapter::SelectSchema(const std::wstring& id) {
  if (!id.empty() && WideToUtf8(id) != impl_->schema) {
    return Result<void>::Fail(ErrorCode::kUnsupported, "schema is fixed when the engine opens");
  }
  return Result<void>::Ok();
}

Result<void> EngineAdapter::Deploy() { return Result<void>::Ok(); }
std::wstring EngineAdapter::SharedDataDir() const { return impl_->config.app_dir; }
std::wstring EngineAdapter::UserDataDir() const { return impl_->config.user_dir; }
std::string EngineAdapter::LibraryVersion() { return "librime-1.18.0-t9"; }
bool EngineAdapter::HasRealEngine() { return true; }

EngineSession::EngineSession() : impl_(new Impl()) {}
EngineSession::~EngineSession() {
  if (impl_ && impl_->session) focus_rime_session_close(impl_->session);
}

Result<KeyResult> EngineSession::ProcessKey(unsigned int vkey, bool ctrl, bool shift, bool alt) {
  InputKey key;
  key.vkey = vkey;
  key.mods = (ctrl ? kModCtrl : 0) | (shift ? kModShift : 0) | (alt ? kModAlt : 0);
  return ProcessInputKey(key);
}

Result<KeyResult> EngineSession::ProcessInputKey(const InputKey& key) {
  if (!valid()) return Result<KeyResult>::Fail(ErrorCode::kNotInitialized, "invalid session");
  if ((key.mods & (kModCtrl | kModAlt)) != 0) return Result<KeyResult>::Ok(KeyResult::Ignored());
  const auto analysis = AnalyzeKey(key);
  if (!impl_->literal.empty()) return ProcessLiteralKey(key, analysis);
  if (analysis.category == KeyCategory::kBackspace) {
    if (!focus_rime_composing(impl_->session)) return Result<KeyResult>::Ok(KeyResult::Ignored());
    if (!focus_rime_backspace(impl_->session)) return Result<KeyResult>::Ok(KeyResult::Ignored());
    return Result<KeyResult>::Ok(focus_rime_composing(impl_->session) ? KeyResult::Processed() : KeyResult::Cancel());
  }
  if (analysis.category == KeyCategory::kCancel) {
    while (focus_rime_composing(impl_->session)) {
      if (!focus_rime_backspace(impl_->session)) break;
    }
    return Result<KeyResult>::Ok(KeyResult::Cancel());
  }
  if (analysis.category == KeyCategory::kPageDown || analysis.category == KeyCategory::kPageUp) {
    const int backward = analysis.category == KeyCategory::kPageUp ? 1 : 0;
    return Result<KeyResult>::Ok(focus_rime_turn_page(impl_->session, backward) ? KeyResult::Processed()
                                                                               : KeyResult::Ignored());
  }
  if (!impl_->digits_are_input && analysis.category == KeyCategory::kSelectCandidate &&
      focus_rime_composing(impl_->session)) {
    auto selected = SelectCandidateByIndex(analysis.select_display_index);
    if (!selected.ok()) return Result<KeyResult>::Ok(KeyResult::Processed());
    return Result<KeyResult>::Ok(focus_rime_composing(impl_->session) ? KeyResult::Processed()
                                                                     : KeyResult::Commit(selected.value()));
  }
  if (analysis.category == KeyCategory::kCommit) {
    if (!focus_rime_composing(impl_->session)) return Result<KeyResult>::Ok(KeyResult::Ignored());
    if (key.vkey == VK_RETURN) {
      // 回车提交原码：拼音之间只有空格，按既有规则去掉普通空格后整串上屏。
      // 不选词，因此不会写学习。
      const std::wstring preedit = CompositionText();
      const std::wstring raw = StripSpaces(preedit);
      CancelComposition();
      impl_->pending_raw = raw;
      return Result<KeyResult>::Ok(KeyResult::Commit(raw));
    }
    auto selected = SelectCandidate(0);
    if (!selected.ok()) return Result<KeyResult>::Ok(KeyResult::Processed());
    return Result<KeyResult>::Ok(focus_rime_composing(impl_->session) ? KeyResult::Processed()
                                                                     : KeyResult::Commit(selected.value()));
  }
  // 与 focus.schema.yaml 的 key_binder 一致：有候选时 minus→下一页、equal→上一页。
  // 已经在首页或末页时仍吃掉按键，避免把 `-`/`=` 插进正在编辑的文字。
  if ((analysis.codepoint == '-' || analysis.codepoint == '=') && focus_rime_composing(impl_->session)) {
    FocusRimePage page{};
    if (focus_rime_page(impl_->session, &page) && page.count > 0) {
      const int backward = analysis.codepoint == '=' ? 1 : 0;
      focus_rime_turn_page(impl_->session, backward);
      return Result<KeyResult>::Ok(KeyResult::Processed());
    }
  }
  // 未选词的拼音组合里按句点：不选词、不输出「。」，转成原文组合，
  // 让 `xiaomi.com`、`xiaomi.cn/1` 原样上屏。退格删回原始拼音即恢复候选。
  if (analysis.codepoint == '.' && focus_rime_composing(impl_->session)) {
    const std::wstring preedit = CompositionText();
    if (IsPinyinOnly(preedit)) {
      impl_->literal = preedit;
      impl_->literal_base = preedit;
      impl_->literal.push_back(L'.');
      impl_->literal_cursor = impl_->literal.size();
      return Result<KeyResult>::Ok(KeyResult::Processed());
    }
  }
  const std::wstring punctuation = ChinesePunctuation(analysis.codepoint);
  if (!punctuation.empty()) {
    std::wstring committed;
    if (focus_rime_composing(impl_->session)) {
      auto selected = SelectCandidate(0);
      if (selected.ok() && !focus_rime_composing(impl_->session)) committed = selected.value();
      else if (focus_rime_composing(impl_->session)) {
        committed = CompositionText();
        CancelComposition();
      }
    }
    return Result<KeyResult>::Ok(KeyResult::Commit(committed + punctuation));
  }
  const std::string ascii = OneAscii(analysis.codepoint);
  if (ascii.empty()) return Result<KeyResult>::Ok(KeyResult::Ignored());
  if (!impl_->digits_are_input && ascii[0] >= '0' && ascii[0] <= '9' && focus_rime_composing(impl_->session)) {
    return Result<KeyResult>::Ok(KeyResult::Ignored());
  }
  if (!focus_rime_push_ascii(impl_->session, ascii.c_str())) {
    // 引擎拒绝这个字符（例如空组合时的数字）：空组合交还宿主直通，
    // 组合中吃掉按键，避免把数字塞进拼音串。
    return Result<KeyResult>::Ok(focus_rime_composing(impl_->session) ? KeyResult::Processed()
                                                                     : KeyResult::Ignored());
  }
  return Result<KeyResult>::Ok(KeyResult::Processed());
}

// 原文组合：文档里显示 literal，引擎侧组合保持不动，直到提交或取消。
Result<KeyResult> EngineSession::ProcessLiteralKey(const InputKey& key,
                                                   const KeyAnalysis& analysis) {
  switch (analysis.category) {
    case KeyCategory::kCancel: {
      impl_->literal.clear();
      impl_->literal_base.clear();
      impl_->literal_cursor = 0;
      CancelComposition();
      return Result<KeyResult>::Ok(KeyResult::Cancel());
    }
    case KeyCategory::kCommit: {
      // 空格与回车都提交原文；原文里不应有空格，仍按原码规则去掉。
      std::wstring text = StripSpaces(impl_->literal);
      impl_->literal.clear();
      impl_->literal_base.clear();
      impl_->literal_cursor = 0;
      CancelComposition();
      impl_->pending_raw = text;
      return Result<KeyResult>::Ok(KeyResult::Commit(text));
    }
    case KeyCategory::kBackspace: {
      if (impl_->literal_cursor > 0) {
        impl_->literal.erase(--impl_->literal_cursor, 1);
      }
      if (impl_->literal.empty()) {
        impl_->literal_base.clear();
        CancelComposition();
        return Result<KeyResult>::Ok(KeyResult::Cancel());
      }
      if (impl_->literal == impl_->literal_base) {
        // 删回进入原文时的拼音：交还引擎组合，候选立刻恢复。
        impl_->literal.clear();
        impl_->literal_base.clear();
        impl_->literal_cursor = 0;
      }
      return Result<KeyResult>::Ok(KeyResult::Processed());
    }
    default:
      break;
  }
  if (key.vkey == VK_LEFT && impl_->literal_cursor > 0) {
    --impl_->literal_cursor;
    return Result<KeyResult>::Ok(KeyResult::Processed());
  }
  if (key.vkey == VK_RIGHT && impl_->literal_cursor < impl_->literal.size()) {
    ++impl_->literal_cursor;
    return Result<KeyResult>::Ok(KeyResult::Processed());
  }
  const uint32_t codepoint = analysis.codepoint;
  if (codepoint > 0x20 && codepoint <= 0x7e) {
    impl_->literal.insert(impl_->literal.begin() + static_cast<long>(impl_->literal_cursor),
                          static_cast<wchar_t>(codepoint));
    ++impl_->literal_cursor;
    return Result<KeyResult>::Ok(KeyResult::Processed());
  }
  // 其余键（翻页、数字选词等）在原文里没有意义，吃掉避免误触。
  return Result<KeyResult>::Ok(KeyResult::Processed());
}

CandidateList EngineSession::Candidates(bool) const {
  CandidateList list;
  if (!valid()) return list;
  // 原文组合里没有候选：显示候选会把「网址输入」误导成选词。
  if (!impl_->literal.empty()) return list;
  FocusRimePage page{};
  if (!focus_rime_page(impl_->session, &page) || page.count <= 0) return list;
  std::vector<Candidate> items;
  items.reserve(static_cast<size_t>(page.count));
  for (int i = 0; i < page.count; ++i) {
    Candidate item;
    item.text = Utf8ToWide(page.items[i].text ? page.items[i].text : "");
    // 候选条只画词。拼音留在文档里的组合串，不把方案注释叠到下一个词上。
    item.comment.clear();
    item.index = static_cast<size_t>(i + 1);
    items.push_back(std::move(item));
  }
  const size_t page_size = page.page_size > 0 ? static_cast<size_t>(page.page_size) : items.size();
  // total 只是页码指示的下界：C API 不给候选总数，按「已看到这么多」上报，
  // 否则 page_count 恒为 1，末页判断会把还有下一页的情况当成末页。
  const size_t total = static_cast<size_t>(page.page_no) * page_size + items.size();
  list.SetPage(std::move(items), static_cast<size_t>(page.page_no), page_size, total);
  return list;
}

bool EngineSession::has_composition() const {
  if (!valid()) return false;
  if (!impl_->literal.empty()) return true;
  return focus_rime_composing(impl_->session) != 0;
}
bool EngineSession::is_literal_composition() const {
  return valid() && !impl_->literal.empty();
}
std::wstring EngineSession::CompositionText() const {
  if (!valid()) return {};
  if (!impl_->literal.empty()) return impl_->literal;
  FocusRimePage page{};
  if (!focus_rime_page(impl_->session, &page) || !page.preedit) return {};
  return Utf8ToWide(page.preedit);
}
size_t EngineSession::CompositionCursor() const {
  if (!impl_->literal.empty()) return impl_->literal_cursor;
  return CompositionText().size();
}

Result<std::wstring> EngineSession::SelectCandidate(size_t offset) {
  if (!valid() || !has_composition()) return Result<std::wstring>::Fail(ErrorCode::kNotFound, "no composition");
  if (!impl_->literal.empty()) return Result<std::wstring>::Fail(ErrorCode::kNotFound, "literal composition");
  FocusRimePage page{};
  if (!focus_rime_page(impl_->session, &page) || offset >= static_cast<size_t>(page.count)) {
    return Result<std::wstring>::Fail(ErrorCode::kNotFound, "candidate unavailable");
  }
  const std::wstring shown = Utf8ToWide(page.items[offset].text ? page.items[offset].text : "");
  const std::wstring preedit = Utf8ToWide(page.preedit ? page.preedit : "");
  char commit[512] = {};
  if (!focus_rime_select_page(impl_->session, static_cast<int>(offset), commit, sizeof commit)) {
    return Result<std::wstring>::Fail(ErrorCode::kEngineError, "select failed");
  }
  if (commit[0] != '\0') {
    // 组合已经结束：记下原码，宿主提交失败时据此重建组合。
    impl_->pending_raw = StripSpaces(preedit);
    return Result<std::wstring>::Ok(Utf8ToWide(commit));
  }
  return Result<std::wstring>::Ok(shown);
}

void EngineSession::RecordCandidateFeedback(size_t, const std::vector<size_t>&) {}
Result<std::wstring> EngineSession::SelectVisibleCandidate(size_t offset, const std::vector<size_t>&) {
  return SelectCandidate(offset);
}
Result<std::wstring> EngineSession::SelectCandidateByIndex(size_t display_index) {
  if (display_index == 0) return Result<std::wstring>::Fail(ErrorCode::kInvalidArgument, "index starts at one");
  return SelectCandidate(display_index - 1);
}
bool EngineSession::NextPage() {
  return valid() && impl_->literal.empty() && focus_rime_turn_page(impl_->session, 0) != 0;
}
bool EngineSession::PrevPage() {
  return valid() && impl_->literal.empty() && focus_rime_turn_page(impl_->session, 1) != 0;
}
Result<std::wstring> EngineSession::Commit() { return SelectCandidate(0); }
void EngineSession::AcknowledgeHostCommit(bool succeeded) {
  if (!valid()) return;
  if (succeeded) {
    impl_->pending_raw.clear();
    focus_rime_host_commit(impl_->session, 1);
    return;
  }
  // 失败：先按 librime 的未处理键回滚刚写入的用户词（3 秒内有效），
  // 再把原码重新喂回引擎，让组合和候选回到用户眼前，可以重试。
  // 重试是一次新的选词，学习只会在真正成功的那次记一次。
  focus_rime_host_commit(impl_->session, 0);
  if (!impl_->pending_raw.empty() && !focus_rime_composing(impl_->session)) {
    focus_rime_push_ascii(impl_->session, WideToUtf8(impl_->pending_raw).c_str());
  }
  impl_->pending_raw.clear();
}
void EngineSession::CancelComposition() {
  if (!valid()) return;
  impl_->literal.clear();
  impl_->literal_base.clear();
  impl_->literal_cursor = 0;
  impl_->pending_raw.clear();
  while (focus_rime_composing(impl_->session)) {
    if (!focus_rime_backspace(impl_->session)) break;
  }
}

// 选项不是空实现：本地存一份供 GetOption 读，同时转给 librime 的会话选项。
//
// 需要说清边界：`ascii_mode` 在 TSF 里由处理器自己门控（英文模式整键直通），
// 这里转发只是让方案里的 ascii_composer 与状态一致；`learning_enabled` 在
// librime 里没有运行时开关（Memory 在 commit_notifier 上直接写 userdb，
// translator/enable_user_dict 只在组件构造时读配置），所以密码框不学习靠的是
// 「按键根本不进引擎」这条直通路径，而不是这个选项。
void EngineSession::SetOption(const char* name, bool value) {
  if (name == nullptr || *name == '\0') return;
  auto it = impl_->options.find(name);
  if (it != impl_->options.end() && it->second == value) return;
  impl_->options[name] = value;
  if (!valid()) return;
  focus_rime_set_option(impl_->session, name, value ? 1 : 0);
  if (std::strcmp(name, "learning_enabled") == 0) {
    focus_rime_set_option(impl_->session, "translator/enable_user_dict", value ? 1 : 0);
  }
}
bool EngineSession::GetOption(const char* name) const {
  if (name == nullptr) return false;
  const auto it = impl_->options.find(name);
  return it != impl_->options.end() && it->second;
}
bool EngineSession::valid() const { return impl_ && impl_->valid && impl_->session; }
std::wstring EngineSession::SchemaId() const {
  return impl_ && impl_->engine ? Utf8ToWide(impl_->engine->schema) : std::wstring();
}

}  // namespace focus
