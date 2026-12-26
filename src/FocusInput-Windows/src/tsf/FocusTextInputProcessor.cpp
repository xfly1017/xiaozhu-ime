// tsf/FocusTextInputProcessor.cpp — TSF 实现
//
// 所有接口签名均对照 Windows SDK 10.0.26100.0\um\msctf.h 核实。
//
// 本轮（G4-a）改动要点：
//   1. 组合态从「画在候选窗里」改为真正的 ITfComposition，拼音进文档。
//   2. 中英切换改为单按 Shift；`;` `'` 恢复为正常标点。
//   3. 候选窗锚点优先 ITfContextView::GetTextExt，取不到才逐级回退。
//   4. 引擎初始化移出按键路径 + 命名互斥 + 失败冷却重试。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include "tsf/FocusTextInputProcessor.h"

#include <shellapi.h>
#include <inputscope.h>

#include <string>
#include <fstream>
#include <filesystem>

#include "common/Logger.h"
#include "config/AppPaths.h"
#include "tsf/CaretAnchor.h"
#include "tsf/CaretPositioner.h"
#include "tsf/FocusComServer.h"
#include "tsf/FocusKeyMap.h"
#include "tsf/FocusMenu.h"
#include "tsf/FocusProbe.h"
#include "ui/CandidatePresenter.h"

namespace focus {
namespace {
bool ManagementBundleReady(const std::wstring& executable) {
  std::ifstream source(std::filesystem::path(executable), std::ios::binary);
  if (!source) return false;
  source.seekg(0, std::ios::end);
  const auto length = source.tellg();
  if (length < std::streamoff(88)) return false;
  const auto count = (std::min)(std::streamoff(65536), std::streamoff(length));
  source.seekg(length - count);
  std::string tail(static_cast<size_t>(count), '\0');
  if (!source.read(tail.data(), count)) return false;
  const std::string magic("MEI\x0c\x0b\x0a\x0b\x0e", 8);
  const auto cookie = tail.rfind(magic);
  if (cookie == std::string::npos || cookie + 88 > tail.size()) return false;
  uint32_t package = 0;
  for (size_t i = 0; i < 4; ++i) package = (package << 8) | static_cast<unsigned char>(tail[cookie+8+i]);
  if (package < 88 || package > static_cast<uint64_t>(length-count)+cookie+88) return false;
  const auto runtime = std::filesystem::path(executable).parent_path() / L"transfer-runtime";
  std::error_code error;
  return std::filesystem::is_regular_file(runtime / L"base_library.zip", error) &&
         std::filesystem::is_regular_file(runtime / L"python313.dll", error);
}
std::wstring ManagementExecutable() {
  const auto bundled = std::filesystem::path(ModulePath()).parent_path() / L"management" / L"focus-quick-transfer.exe";
  if (ManagementBundleReady(bundled.wstring())) return bundled.wstring();
  wchar_t folder[32768] = {};
  const auto length = ::GetEnvironmentVariableW(L"ProgramFiles", folder, 32768);
  return length && length < 32768 ? std::wstring(folder, length) + L"\\FocusInput\\management\\focus-quick-transfer.exe" : L"";
}
constexpr char kLogComp[] = "tsf";
// GUID_PROP_INPUTSCOPE from the Windows SDK InputScope.h (not in uuid.lib).
constexpr GUID kInputScopeProperty = {0x1713dd5a, 0x68e7, 0x4a5b,
    {0x9a, 0xf6, 0x59, 0x2a, 0x59, 0x5c, 0x77, 0x8d}};

// ---------------------------------------------------------------------------
// 编辑任务（2026-11-10 第一阶段改造）
//
// 硬约束：任务可能在异步回调里执行，那时调用方栈帧已经消失。因此任务只允许
// 持有三类东西：
//   1. 值（std::wstring、POD 结构）
//   2. 引用计数的 COM 指针（ComRef<ITfContext> / ComRef<ITfComposition>）
//   3. 与处理器共享的版本守卫（VersionedEditSessionTask 的 EditSessionGuard）
// 结果一律通过 std::shared_ptr<...> 回传，绝不接收栈地址。
//
// 本阶段仍然只发 TF_ES_SYNC 请求，行为与改造前一致；任务化是为了让"改成异步"
// 只需要换一个 flags 参数，而不是重写所有回调的捕获方式。
// ---------------------------------------------------------------------------

// 学习许可探测（只读）：密码/私有输入域不得学习。
struct LearningScopeOutcome {
  bool password = false;
  // 微信、Win11 记事本等宿主不提供 InputScope 也不是经典 EDIT；这类无法判定的
  // 输入框同样识别不出密码，默认拒绝只会让学习失效而不增加保护，故默认允许。
  bool allowed = true;
  // 0=无法判定 1=InputScope 2=经典 EDIT 样式
  unsigned source = 0;
};

bool HostDisablesKeyboard(ITfContext* context) {
  if (!context) return false;
  ITfCompartmentMgr* manager = nullptr;
  if (FAILED(context->QueryInterface(IID_PPV_ARGS(&manager)))) return false;

  bool disabled = false;
  for (const GUID* id : {&GUID_COMPARTMENT_KEYBOARD_DISABLED,
                         &GUID_COMPARTMENT_EMPTYCONTEXT}) {
    ITfCompartment* compartment = nullptr;
    if (FAILED(manager->GetCompartment(*id, &compartment))) continue;
    VARIANT value;
    ::VariantInit(&value);
    disabled = SUCCEEDED(compartment->GetValue(&value)) &&
               value.vt == VT_I4 && value.lVal != 0;
    ::VariantClear(&value);
    compartment->Release();
    if (disabled) break;
  }
  manager->Release();
  return disabled;
}

class LearningScopeTask final : public EditSessionTask {
 public:
  LearningScopeTask(ITfContext* context,
                    std::shared_ptr<LearningScopeOutcome> outcome)
      : context_(context), outcome_(std::move(outcome)) {}

  HRESULT Execute(TfEditCookie cookie) override {
    ITfContext* context = context_.get();
    if (context == nullptr || outcome_ == nullptr) return E_UNEXPECTED;
    bool resolved = false;
    ITfReadOnlyProperty* property = nullptr;
    ITfRange* range = nullptr;
    TF_SELECTION selection = {}; ULONG fetched = 0;
    VARIANT value; ::VariantInit(&value);
    if (SUCCEEDED(context->GetAppProperty(kInputScopeProperty, &property)) && property &&
        SUCCEEDED(context->GetSelection(cookie, TF_DEFAULT_SELECTION, 1, &selection, &fetched)) &&
        fetched == 1 && (range = selection.range) &&
        SUCCEEDED(property->GetValue(cookie, range, &value)) &&
        value.vt == VT_UNKNOWN && value.punkVal) {
      ITfInputScope* scope = nullptr;
      if (SUCCEEDED(value.punkVal->QueryInterface(IID_ITfInputScope, reinterpret_cast<void**>(&scope)))) {
        InputScope* scopes = nullptr; UINT count = 0;
        if (SUCCEEDED(scope->GetInputScopes(&scopes, &count)) && count > 0) {
          resolved = true;
          outcome_->source = 1;
          outcome_->allowed = true;
          for (UINT i = 0; i < count; ++i) {
            if (scopes[i] == IS_PASSWORD || scopes[i] == IS_NUMERIC_PASSWORD) outcome_->password = true;
            if (scopes[i] == IS_PASSWORD ||
                scopes[i] == IS_NUMERIC_PASSWORD || scopes[i] == IS_PRIVATE) outcome_->allowed = false;
          }
        }
        ::CoTaskMemFree(scopes); scope->Release();
      }
    }
    ::VariantClear(&value);
    if (range) range->Release();
    if (property) property->Release();
    if (!resolved) {
      // Classic edit controls often omit an input-scope property. Their native
      // password/read-only styles still let us distinguish ordinary text safely.
      const HWND focused = ::GetFocus();
      wchar_t name[64] = {};
      if (focused && ::GetClassNameW(focused, name, 64) &&
          (::lstrcmpiW(name, L"EDIT") == 0 || ::lstrcmpiW(name, L"RichEdit20W") == 0 ||
           ::lstrcmpiW(name, L"RICHEDIT50W") == 0)) {
        const LONG_PTR style = ::GetWindowLongPtrW(focused, GWL_STYLE);
        outcome_->source = 2;
        outcome_->password = (style & ES_PASSWORD) != 0;
        outcome_->allowed = (style & (ES_PASSWORD | ES_READONLY)) == 0;
      }
    }
    return S_OK;
  }

 private:
  ComRef<ITfContext> context_;
  std::shared_ptr<LearningScopeOutcome> outcome_;
};

// 配对符号探测的共用结果。
struct PairProbeOutcome {
  bool handled = false;
};

// 空组合 + 退格：判断光标左侧是否是"配对符号的左半"，是则由输入法整对删除。
// 只读探测，结果必须在同一帧内使用，因此仍走同步只读会话。
class BackspacePairProbeTask final : public EditSessionTask {
 public:
  BackspacePairProbeTask(ITfContext* context,
                         std::shared_ptr<PairProbeOutcome> outcome)
      : context_(context), outcome_(std::move(outcome)) {}

  HRESULT Execute(TfEditCookie ec) override {
    ITfContext* context = context_.get();
    if (context == nullptr || outcome_ == nullptr) return E_UNEXPECTED;
    TF_SELECTION selected{}; ULONG count = 0;
    if (FAILED(context->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &selected, &count)) ||
        count != 1 || selected.range == nullptr) {
      // 取不到唯一选区就什么都不做；但若 TSF 仍给了 range，必须放掉。
      if (selected.range != nullptr) selected.range->Release();
      return S_OK;
    }
    BOOL empty = FALSE; LONG moved = 0;
    if (SUCCEEDED(selected.range->IsEmpty(ec, &empty)) && empty) {
      selected.range->ShiftStart(ec, -1, &moved, nullptr);
      selected.range->ShiftEnd(ec, 1, &moved, nullptr);
      wchar_t chars[2]{};
      selected.range->GetText(ec, 0, chars, 2, &count);
      const std::wstring pairs = L"“”‘’《》（）【】「」『』";
      const auto at = pairs.find(std::wstring(chars, count));
      outcome_->handled = count == 2 && at != std::wstring::npos && at % 2 == 0;
    }
    selected.range->Release();
    return S_OK;
  }

 private:
  ComRef<ITfContext> context_;
  std::shared_ptr<PairProbeOutcome> outcome_;
};

// 空组合下的「右半配对符号」与「退格删整对」。
class PairPunctuationTask final : public EditSessionTask {
 public:
  PairPunctuationTask(ITfContext* context, UINT vkey, wchar_t closing,
                      std::shared_ptr<PairProbeOutcome> outcome)
      : context_(context),
        vkey_(vkey),
        closing_(closing),
        outcome_(std::move(outcome)) {}

  HRESULT Execute(TfEditCookie ec) override {
    ITfContext* context = context_.get();
    if (context == nullptr || outcome_ == nullptr) return E_UNEXPECTED;
    TF_SELECTION selection{};
    ULONG fetched = 0;
    if (FAILED(context->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &selection, &fetched)) || fetched != 1) return S_OK;
    ITfRange* range = selection.range;
    BOOL empty = FALSE;
    if (FAILED(range->IsEmpty(ec, &empty)) || !empty) { range->Release(); return S_OK; }
    LONG moved = 0;
    range->ShiftEnd(ec, 1, &moved, nullptr);
    wchar_t right = 0;
    ULONG count = 0;
    range->GetText(ec, 0, &right, 1, &count);
    if (closing_ && count == 1 && right == closing_) {
      range->Collapse(ec, TF_ANCHOR_END);
      selection.style.ase = TF_AE_NONE;
      outcome_->handled = SUCCEEDED(context->SetSelection(ec, 1, &selection));
    } else if (vkey_ == VK_BACK && count == 1) {
      range->ShiftStart(ec, -1, &moved, nullptr);
      wchar_t pair[2]{};
      range->GetText(ec, 0, pair, 2, &count);
      const std::wstring pairs = L"“”‘’《》（）【】「」『』";
      const auto position = pairs.find(std::wstring(pair, count));
      if (count == 2 && position != std::wstring::npos && position % 2 == 0) {
        outcome_->handled = SUCCEEDED(range->SetText(ec, 0, L"", 0));
        if (outcome_->handled) { range->Collapse(ec, TF_ANCHOR_START); context->SetSelection(ec, 1, &selection); }
      }
    }
    range->Release();
    return S_OK;
  }

 private:
  ComRef<ITfContext> context_;
  UINT vkey_ = 0;
  wchar_t closing_ = 0;
  std::shared_ptr<PairProbeOutcome> outcome_;
};

// 组合文本更新：文本按值持有；需要的组合对象也按引用计数持有。
struct CompositionUpdateOutcome {
  HRESULT set_text = E_FAIL;
  // 若本次会话新建了组合，引用在这里；调用方 take 走后由处理器持有。
  ComRef<ITfComposition> created;
};

class CompositionUpdateTask final : public EditSessionTask {
 public:
  CompositionUpdateTask(ITfContext* context, ITfComposition* existing,
                        std::wstring text, uint32_t cursor,
                        ITfCompositionSink* sink,
                        std::shared_ptr<CompositionUpdateOutcome> outcome)
      : context_(context),
        existing_(existing),
        text_(std::move(text)),
        cursor_(cursor),
        sink_(sink),
        outcome_(std::move(outcome)) {}

  HRESULT Execute(TfEditCookie ec) override {
    ITfContext* context = context_.get();
    if (context == nullptr || outcome_ == nullptr) return E_UNEXPECTED;
    ITfComposition* composition = existing_.get();
    if (composition == nullptr) {
      // 组合必须从一个空 range 开始：取当前选区并收拢到末端。
      TF_SELECTION selection = {};
      ULONG fetched = 0;
      if (FAILED(context->GetSelection(ec, TF_DEFAULT_SELECTION, 1,
                                       &selection, &fetched)) ||
          fetched == 0 || selection.range == nullptr) {
        ProbeLog("composition-no-selection", 0, true);
        return E_FAIL;
      }
      selection.range->Collapse(ec, TF_ANCHOR_END);

      ITfContextComposition* context_composition = nullptr;
      if (FAILED(context->QueryInterface(
              IID_ITfContextComposition,
              reinterpret_cast<void**>(&context_composition))) ||
          context_composition == nullptr) {
        selection.range->Release();
        ProbeLog("composition-no-interface", 0, true);
        return E_FAIL;
      }

      ITfComposition* created = nullptr;
      const HRESULT started = context_composition->StartComposition(
          ec, selection.range, sink_, &created);
      context_composition->Release();
      selection.range->Release();
      ProbeLog("composition-start", static_cast<unsigned>(started),
               FAILED(started));
      if (FAILED(started) || created == nullptr) return E_FAIL;
      outcome_->created.reset(created);
      created->Release();  // outcome_->created 已持有一份
      composition = outcome_->created.get();
    }

    ITfRange* range = nullptr;
    if (FAILED(composition->GetRange(&range)) || range == nullptr) {
      ProbeLog("composition-no-range", 0, true);
      return E_FAIL;
    }
    outcome_->set_text = range->SetText(ec, 0, text_.c_str(),
                                      static_cast<LONG>(text_.size()));
    if (SUCCEEDED(outcome_->set_text)) {
      range->Collapse(ec, TF_ANCHOR_END);
      // 组合串需要有可见插入点，否则光标会停在下划线起点。
      const LONG back = static_cast<LONG>(
          text_.size() - (std::min)(text_.size(), static_cast<size_t>(cursor_)));
      if (back) {
        LONG moved = 0;
        range->ShiftStart(ec, -back, &moved, nullptr);
        range->Collapse(ec, TF_ANCHOR_START);
      }
      TF_SELECTION caret = {};
      caret.range = range;
      caret.style.ase = TF_AE_NONE;
      caret.style.fInterimChar = FALSE;
      context->SetSelection(ec, 1, &caret);
    }
    range->Release();
    ProbeLog("composition-set-text",
             static_cast<unsigned>(outcome_->set_text),
             FAILED(outcome_->set_text));
    return outcome_->set_text;
  }

 private:
  ComRef<ITfContext> context_;
  ComRef<ITfComposition> existing_;
  std::wstring text_;
  uint32_t cursor_ = 0;
  ITfCompositionSink* sink_ = nullptr;  // 处理器本身，生命周期 ≥ 组合
  std::shared_ptr<CompositionUpdateOutcome> outcome_;
};

struct CompositionEndOutcome {
  HRESULT set_text = E_FAIL;
};

// 提交组合：EndComposition 可能同步触发 OnCompositionTerminated，
// 所以处理器在发起请求前就把 composition_ 摘掉，这里只按值持有引用。
class CompositionFinishTask final : public EditSessionTask {
 public:
  CompositionFinishTask(ITfContext* context, ITfComposition* composition,
                        std::wstring text,
                        std::shared_ptr<CompositionEndOutcome> outcome)
      : context_(context),
        composition_(composition),
        text_(std::move(text)),
        outcome_(std::move(outcome)) {}

  HRESULT Execute(TfEditCookie ec) override {
    ITfContext* context = context_.get();
    ITfComposition* composition = composition_.get();
    if (context == nullptr || composition == nullptr || outcome_ == nullptr) {
      return E_UNEXPECTED;
    }
    ITfRange* range = nullptr;
    if (SUCCEEDED(composition->GetRange(&range)) && range != nullptr) {
      outcome_->set_text = range->SetText(ec, 0, text_.c_str(),
                                        static_cast<LONG>(text_.size()));
      // Finish the composition before setting the final caret: hosts can
      // restore their own end selection while handling EndComposition.
      composition->EndComposition(ec);
      if (SUCCEEDED(outcome_->set_text)) {
        if (text_.size() >= 2 &&
            std::wstring(L"“”‘’《》（）【】「」『』").find(text_.substr(text_.size() - 2)) != std::wstring::npos) {
          LONG moved = 0;
          range->ShiftEnd(ec, -1, &moved, nullptr);
          ProbeLog("paired-caret-moved", static_cast<unsigned>(moved));
        }
        range->Collapse(ec, TF_ANCHOR_END);
        TF_SELECTION caret = {};
        caret.range = range;
        caret.style.ase = TF_AE_NONE;
        caret.style.fInterimChar = FALSE;
        const auto selected = context->SetSelection(ec, 1, &caret);
        ProbeLog("paired-caret-selection", static_cast<unsigned>(selected), FAILED(selected));
      }
      range->Release();
    } else {
      composition->EndComposition(ec);
    }
    return outcome_->set_text;
  }

 private:
  ComRef<ITfContext> context_;
  ComRef<ITfComposition> composition_;
  std::wstring text_;
  std::shared_ptr<CompositionEndOutcome> outcome_;
};

// 取消组合：清空预编辑文本并结束组合。
class CompositionCancelTask final : public EditSessionTask {
 public:
  CompositionCancelTask(ITfContext* context, ITfComposition* composition)
      : context_(context), composition_(composition) {}

  HRESULT Execute(TfEditCookie ec) override {
    ITfComposition* composition = composition_.get();
    if (composition == nullptr) return E_UNEXPECTED;
    ITfRange* range = nullptr;
    if (SUCCEEDED(composition->GetRange(&range)) && range != nullptr) {
      range->SetText(ec, 0, L"", 0);  // 清掉预编辑文本
      range->Release();
    }
    composition->EndComposition(ec);
    return S_OK;
  }

 private:
  ComRef<ITfContext> context_;
  ComRef<ITfComposition> composition_;
};

// 直接插入文本（无组合时）。
struct InsertOutcome {
  bool inserted = false;
  HRESULT result = E_FAIL;
};

class InsertTextTask final : public EditSessionTask {
 public:
  InsertTextTask(ITfContext* context, std::wstring text,
                 std::shared_ptr<InsertOutcome> outcome)
      : context_(context), text_(std::move(text)), outcome_(std::move(outcome)) {}

  HRESULT Execute(TfEditCookie ec) override {
    ITfContext* context = context_.get();
    if (context == nullptr || outcome_ == nullptr) return E_UNEXPECTED;
    ITfInsertAtSelection* insert = nullptr;
    if (SUCCEEDED(context->QueryInterface(
            IID_ITfInsertAtSelection,
            reinterpret_cast<void**>(&insert))) &&
        insert != nullptr) {
      ITfRange* range = nullptr;
      outcome_->result = insert->InsertTextAtSelection(
          ec, 0, text_.c_str(), static_cast<LONG>(text_.size()), &range);
      ProbeLog("insert-result", static_cast<unsigned>(outcome_->result),
               FAILED(outcome_->result));
      outcome_->inserted = SUCCEEDED(outcome_->result);
      if (range != nullptr) {
        if (outcome_->inserted) {
          if (text_.size() >= 2 &&
              std::wstring(L"“”‘’《》（）【】「」『』").find(text_.substr(text_.size() - 2)) != std::wstring::npos) {
            LONG moved = 0;
            range->ShiftEnd(ec, -1, &moved, nullptr);
          }
          range->Collapse(ec, TF_ANCHOR_END);
          TF_SELECTION selection = {};
          selection.range = range;
          selection.style.ase = TF_AE_NONE;
          selection.style.fInterimChar = FALSE;
          ProbeLog("selection-result",
                   static_cast<unsigned>(
                       context->SetSelection(ec, 1, &selection)));
        }
        range->Release();
      }
      insert->Release();
    }
    return outcome_->inserted ? S_OK : E_FAIL;
  }

 private:
  ComRef<ITfContext> context_;
  std::wstring text_;
  std::shared_ptr<InsertOutcome> outcome_;
};

// 引擎初始化失败后的冷却时间：避免每次按键都在做重活。
constexpr ULONGLONG kEngineRetryCooldownMs = 5000;

// 判断 librime 的部署产物是否已存在。
//
// 为什么必须判断：librime 的 deploy() 会重新编译整本词典（数秒），
// 而 TSF DLL 在每个宿主进程里各持一份引擎 —— 若每次激活都 deploy，
// 多个进程就会同时抢 %APPDATA% 的写锁，表现正是「一会有一会没有」。
// 部署属于安装期动作（Weasel 也交给独立的 WeaselDeployer），
// 运行期只要产物在就直接用。
//
// ⚠️ 必须同时看 staging/ 和 build/：
//   librime 的 Deployer 先编译到 staging/，再由 install 步骤复制到 build/。
//   本项目走的是 api->deploy()，实测产物只落在 staging/，build/ 从不生成 ——
//   早期只查 build/ 导致这个判断永远为假，保护形同失效。
bool HasCompiledDictionary(const std::wstring& dir) {
  if (dir.empty()) return false;
  const std::wstring pattern = dir + L"\\*";
  WIN32_FIND_DATAW data = {};
  HANDLE find = ::FindFirstFileW(pattern.c_str(), &data);
  if (find == INVALID_HANDLE_VALUE) return false;
  bool ready = false;
  do {
    if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;
    const std::wstring name = data.cFileName;
    if (name.size() > 4 && name.compare(name.size() - 4, 4, L".bin") == 0) {
      ready = true;
      break;
    }
  } while (::FindNextFileW(find, &data));
  ::FindClose(find);
  return ready;
}

bool BuildArtifactsReady(const std::wstring& user_dir) {
  if (user_dir.empty()) return false;
  return HasCompiledDictionary(user_dir + L"\\build") ||
         HasCompiledDictionary(user_dir + L"\\staging");
}

// 互斥量的 RAII 包装：无论从哪条路径退出都会释放。
struct MutexGuard {
  HANDLE handle = nullptr;
  explicit MutexGuard(const wchar_t* name) {
    handle = ::CreateMutexW(nullptr, FALSE, name);
    if (handle != nullptr) {
      ProbeDuration duration("perf-engine-init-lock-ms");
      ::WaitForSingleObject(handle, 8000);
    }
  }
  ~MutexGuard() {
    if (handle != nullptr) {
      ::ReleaseMutex(handle);
      ::CloseHandle(handle);
    }
  }
  MutexGuard(const MutexGuard&) = delete;
  MutexGuard& operator=(const MutexGuard&) = delete;
};

}  // namespace

FocusTextInputProcessor::FocusTextInputProcessor() { ModuleObjectCreated(); }

FocusTextInputProcessor::~FocusTextInputProcessor() {
  candidate_window_.Destroy();
  ReleaseComposition();
  RememberContext(nullptr);
  UnregisterSinks();
  // 关键顺序：先释放会话，再释放引擎，保证用户词典落盘。
  session_.reset();
  if (engine_) {
    engine_->Shutdown();
  }
  if (thread_mgr_ != nullptr) {
    thread_mgr_->Release();
    thread_mgr_ = nullptr;
  }
  ModuleObjectDestroyed();
}

// ---------------------------------------------------------------------------
// IUnknown
// ---------------------------------------------------------------------------

STDMETHODIMP FocusTextInputProcessor::QueryInterface(REFIID riid, void** ppv) {
  if (ppv == nullptr) return E_POINTER;
  *ppv = nullptr;

  if (riid == IID_IUnknown || riid == IID_ITfTextInputProcessor) {
    *ppv = static_cast<ITfTextInputProcessor*>(this);
  } else if (riid == IID_ITfTextInputProcessorEx) {
    *ppv = static_cast<ITfTextInputProcessorEx*>(this);
  } else if (riid == IID_ITfKeyEventSink) {
    *ppv = static_cast<ITfKeyEventSink*>(this);
  } else if (riid == IID_ITfThreadMgrEventSink) {
    *ppv = static_cast<ITfThreadMgrEventSink*>(this);
  } else if (riid == IID_ITfTextLayoutSink) {
    *ppv = static_cast<ITfTextLayoutSink*>(this);
  } else if (riid == IID_ITfCompositionSink) {
    *ppv = static_cast<ITfCompositionSink*>(this);
  } else {
    return E_NOINTERFACE;
  }
  AddRef();
  return S_OK;
}

STDMETHODIMP_(ULONG) FocusTextInputProcessor::AddRef() {
  return static_cast<ULONG>(::InterlockedIncrement(&ref_count_));
}

STDMETHODIMP_(ULONG) FocusTextInputProcessor::Release() {
  const LONG n = ::InterlockedDecrement(&ref_count_);
  if (n == 0) delete this;
  return static_cast<ULONG>(n);
}

// ---------------------------------------------------------------------------
// ITfTextInputProcessor / ITfTextInputProcessorEx
// ---------------------------------------------------------------------------

STDMETHODIMP FocusTextInputProcessor::Activate(ITfThreadMgr* ptim,
                                               TfClientId tid) {
  client_id_ = tid;
  return ActivateEx(ptim, tid, TF_TMAE_UIELEMENTENABLEDONLY);
}

STDMETHODIMP FocusTextInputProcessor::ActivateEx(ITfThreadMgr* ptim,
                                                 TfClientId tid,
                                                 DWORD /*dwFlags*/) {
  if (ptim == nullptr) return E_POINTER;
  ProbeLog("activate-begin", static_cast<unsigned>(tid));

  UnregisterSinks();
  client_id_ = tid;
  if (thread_mgr_ != nullptr) {
    thread_mgr_->Release();
  }
  thread_mgr_ = ptim;
  thread_mgr_->AddRef();

  FOCUS_LOG_INFO(kLogComp, "ActivateEx clientId=%u", static_cast<unsigned>(tid));

  const HRESULT hr_sink = RegisterSinks(ptim);
  ProbeLog("register-sinks", static_cast<unsigned>(hr_sink), FAILED(hr_sink));
  if (FAILED(hr_sink)) {
    UnregisterSinks();
    return hr_sink;
  }

  // 引擎在激活时初始化，而不是在按键路径上。
  // 按键路径里做 librime 初始化会让首个按键被系统判超时，用户看到的是「卡住/丢字」。
  const HRESULT hr_engine = SetupEngine();
  ProbeLog("activate-engine", static_cast<unsigned>(hr_engine),
           FAILED(hr_engine));

  // 任务栏语言栏条目：两个按钮（中/英、设置），由系统画在任务栏输入法区域。
  // 与微信输入法同一套机制（ITfLangBarItemButton），不是自绘浮窗。
  lang_bar_.Attach(thread_mgr_, this);
  lang_bar_.SetAsciiMode(ascii_mode_);
  UpdateConversionCompartment();

  ProbeLog("activate-end", 0);
  HANDLE receiver = ::OpenMutexW(SYNCHRONIZE, FALSE,
                                 L"Local\\FocusInputQuickTransferService");
  if (receiver) {
    ::CloseHandle(receiver);
  } else {
    wchar_t local[32768] = {};
    const DWORD length = ::GetEnvironmentVariableW(L"ProgramFiles", local, 32768);
    if (length && length < 32768) {
      const std::wstring executable = ManagementExecutable();
      if (ManagementBundleReady(executable)) {
        ::ShellExecuteW(nullptr, L"open", executable.c_str(), L"--service", nullptr, SW_HIDE);
      } else {
        ProbeLog("management-bundle-invalid", 0, true);
      }
    }
  }
  return S_OK;
}

STDMETHODIMP FocusTextInputProcessor::Deactivate() {
  FOCUS_LOG_INFO(kLogComp, "Deactivate");
  ProbeLog("deactivate", 0);
  // 收尾补写最后一段区间计数：不然最后不到 30 秒的定位数据会随进程一起丢掉。
  FlushCaretTallyIfDue(true);
  // 键盘失活必须清理组合态，否则下次激活会残留拼音。
  ResetComposition(active_context_);
  // 文档明确：TIP 在获得锁之前被 Deactivate 时 DoEditSession 不会被调用。
  // 推进版本号让任何仍在排队的请求自觉作废，不要等它去写一个已换人的文档。
  BumpGeneration();
  UnregisterSinks();
  lang_bar_.Detach();
  candidate_window_.Destroy();
  RememberContext(nullptr);
  return S_OK;
}

HRESULT FocusTextInputProcessor::RegisterSinks(ITfThreadMgr* ptim) {
  if (ptim == nullptr) return E_POINTER;

  // AdviseSink 定义在 ITfSource 上，ITfThreadMgr 需先 QI 才能拿到。
  // 焦点/上下文变化：切控件时必须清组合，否则拼音会「跳」到新控件。
  ITfSource* source = nullptr;
  HRESULT hr = ptim->QueryInterface(IID_ITfSource,
                                    reinterpret_cast<void**>(&source));
  if (FAILED(hr) || source == nullptr) {
    FOCUS_LOG_ERROR(kLogComp, "取 ITfSource 失败");
    errors_.fetch_add(1, std::memory_order_relaxed);
    return E_FAIL;
  }
  // AdviseSink 第三参是 IUnknown*：多继承下需用 QI 精确定位到目标接口，
  // 直接 static_cast 到 IUnknown* 有歧义。
  ITfThreadMgrEventSink* sink = nullptr;
  hr = QueryInterface(IID_ITfThreadMgrEventSink,
                      reinterpret_cast<void**>(&sink));
  if (FAILED(hr) || sink == nullptr) {
    source->Release();
    FOCUS_LOG_ERROR(kLogComp, "QueryInterface(ThreadMgrEventSink) 失败");
    errors_.fetch_add(1, std::memory_order_relaxed);
    return E_FAIL;
  }
  hr = source->AdviseSink(IID_ITfThreadMgrEventSink, sink,
                          &cookie_thread_mgr_);
  sink->Release();
  source->Release();
  if (FAILED(hr)) {
    FOCUS_LOG_ERROR(kLogComp, "AdviseSink(ThreadMgrEventSink) 失败");
    errors_.fetch_add(1, std::memory_order_relaxed);
    return hr;
  }

  // 按键入口。SDK 签名：AdviseKeyEventSink(tid, pSink, fForeground)，无 cookie 参数。
  ITfKeystrokeMgr* key_mgr = nullptr;
  hr = ptim->QueryInterface(IID_ITfKeystrokeMgr,
                            reinterpret_cast<void**>(&key_mgr));
  if (SUCCEEDED(hr) && key_mgr != nullptr) {
    hr = key_mgr->AdviseKeyEventSink(client_id_, this, TRUE);
    key_mgr->Release();
    if (FAILED(hr)) {
      FOCUS_LOG_ERROR(kLogComp, "AdviseKeyEventSink 失败");
      errors_.fetch_add(1, std::memory_order_relaxed);
      return hr;
    }
    cookie_key_event_ = 1;  // 标志已注册（真实注销按 tid 进行）
  } else {
    FOCUS_LOG_ERROR(kLogComp, "取 ITfKeystrokeMgr 失败");
    errors_.fetch_add(1, std::memory_order_relaxed);
    return E_FAIL;
  }

  return S_OK;
}

void FocusTextInputProcessor::UnregisterSinks() {
  if (thread_mgr_ == nullptr) return;

  // KeyEventSink 按 clientId 注销，无 cookie。
  if (cookie_key_event_ != 0) {
    ITfKeystrokeMgr* key_mgr = nullptr;
    if (SUCCEEDED(thread_mgr_->QueryInterface(
            IID_ITfKeystrokeMgr, reinterpret_cast<void**>(&key_mgr))) &&
        key_mgr != nullptr) {
      key_mgr->UnadviseKeyEventSink(client_id_);
      key_mgr->Release();
    }
    cookie_key_event_ = 0;
  }

  // ThreadMgr sink 按 cookie 注销，需先取 ITfSource。
  if (cookie_thread_mgr_ != 0) {
    ITfSource* source = nullptr;
    if (SUCCEEDED(thread_mgr_->QueryInterface(
            IID_ITfSource, reinterpret_cast<void**>(&source))) &&
        source != nullptr) {
      source->UnadviseSink(cookie_thread_mgr_);
      source->Release();
    }
    cookie_thread_mgr_ = 0;
  }
}

HRESULT FocusTextInputProcessor::SetupEngine() {
  ProbeDuration duration("perf-engine-init-ms");
  if (session_ != nullptr) {
    return S_OK;  // 已就绪
  }

  // 冷却重试：一次失败不再让本进程永久失效（旧实现就栽在这里）。
  const ULONGLONG now = ::GetTickCount64();
  if (engine_attempted_ && now - engine_attempt_ms_ < kEngineRetryCooldownMs) {
    return E_FAIL;
  }
  engine_attempted_ = true;
  engine_attempt_ms_ = now;
  ++engine_attempts_;

  ProbeLog("engine-begin", static_cast<unsigned>(engine_attempts_));

  const std::wstring module_path = ModulePath();
  if (module_path.empty()) {
    ProbeLog("engine-no-module-path", 0, true);
    return E_FAIL;
  }
  {
    // 只记整数：目录的 FNV-1a 哈希区分根目录兼容入口与版本目录，文件日期区分新旧 DLL。
    const std::wstring dir = module_path.substr(0, module_path.find_last_of(L"\\/"));
    unsigned hash = 2166136261u;
    for (wchar_t ch : dir) { hash ^= static_cast<unsigned>(::towlower(ch)); hash *= 16777619u; }
    ProbeLog("module-dir-hash", hash);
    WIN32_FILE_ATTRIBUTE_DATA data = {};
    SYSTEMTIME st = {};
    if (::GetFileAttributesExW(module_path.c_str(), GetFileExInfoStandard, &data) &&
        ::FileTimeToSystemTime(&data.ftLastWriteTime, &st))
      ProbeLog("module-date", st.wYear * 1000000u + st.wMonth * 10000u + st.wDay * 100u + st.wHour);
  }
  auto paths = AppPaths::ForExecutable(module_path);
  // The dedicated test host can isolate learning without touching account data.
  wchar_t host_path[MAX_PATH] = {}, test_user[MAX_PATH] = {};
  ::GetModuleFileNameW(nullptr, host_path, MAX_PATH);
  const std::wstring host(host_path);
  const auto filename = host.substr(host.find_last_of(L"\\/") + 1);
  const DWORD test_length = ::GetEnvironmentVariableW(L"FOCUS_TSF_TEST_USER_DIR", test_user, MAX_PATH);
  if (::lstrcmpiW(filename.c_str(), L"focus_tsf_host_test.exe") == 0 && test_length > 0 && test_length < MAX_PATH)
    paths = AppPaths::ForTesting(module_path.substr(0, module_path.find_last_of(L"\\/")), test_user);
  const auto ensured = paths.EnsureUserDirs();
  if (!ensured.ok()) {
    ProbeLog("engine-user-dirs", 0, true);
    FOCUS_LOG_ERROR(kLogComp, "用户目录准备失败");
    errors_.fetch_add(1, std::memory_order_relaxed);
    return E_FAIL;
  }

  EngineConfig cfg;
  cfg.app_dir = paths.shared_data_dir();
  cfg.user_dir = paths.user_dir();
  cfg.enable_logging = false;
  cfg.initial_schema = L"focus";
#ifdef FOCUS_ENABLE_MATURE_CORE
  cfg.use_mature_core = true;
  cfg.user_dir += L"\\mature-test-v1";
#endif

  auto engine = EngineAdapter::Create(cfg);
  if (!engine.ok()) {
    ProbeLog("engine-create", 0, true);
    FOCUS_LOG_ERROR(kLogComp, "引擎创建失败");
    errors_.fetch_add(1, std::memory_order_relaxed);
    return E_FAIL;
  }

  engine_ = std::make_shared<EngineAdapter>(std::move(engine).value());

  // 多进程互斥：initialize 会写 user_dir，多个宿主同时进来会互相破坏。
  MutexGuard gate(L"Local\\FocusInput-Rime-Init");

  const auto init = engine_->Initialize();
  if (!init.ok()) {
    const auto& reason = init.error().message;
    const char* stage = "engine-initialize";
    if (reason == "dictionary unavailable") stage = "engine-dictionary";
    else if (reason == "invalid learning snapshot") stage = "engine-local-learning";
    else if (reason == "invalid account learning") stage = "engine-account-learning";
    else if (reason == "invalid knowledge index") stage = "engine-knowledge";
    ProbeLog(stage, static_cast<unsigned>(init.error().code), true);
    FOCUS_LOG_WARN(kLogComp, "引擎初始化失败");
    errors_.fetch_add(1, std::memory_order_relaxed);
    engine_->Shutdown();
    engine_.reset();
    return E_FAIL;
  }

  // 只有部署产物缺失时才 deploy。产物齐备时直接 load，毫秒级。
  if (BuildArtifactsReady(cfg.user_dir)) {
    ProbeLog("engine-deploy-skipped", 1);
  } else {
    const auto deployed = engine_->Deploy();
    ProbeLog("engine-deploy", 0, !deployed.ok());
    if (!deployed.ok()) {
      FOCUS_LOG_ERROR(kLogComp, "引擎部署失败");
      errors_.fetch_add(1, std::memory_order_relaxed);
      engine_->Shutdown();
      engine_.reset();
      return E_FAIL;
    }
  }

  auto session = engine_->CreateSession();
  if (!session.ok()) {
    ProbeLog("engine-session", 0, true);
    FOCUS_LOG_ERROR(kLogComp, "会话创建失败");
    errors_.fetch_add(1, std::memory_order_relaxed);
    engine_->Shutdown();
    engine_.reset();
    return E_FAIL;
  }

  session_ = std::move(session).value();
  session_->SetOption("ascii_mode", ascii_mode_);
  ProbeLog("engine-ready", 1);
  FOCUS_LOG_INFO(kLogComp, "引擎就绪");
  return S_OK;
}

// ---------------------------------------------------------------------------
// ITfKeyEventSink — 真实按键入口
// ---------------------------------------------------------------------------

STDMETHODIMP FocusTextInputProcessor::OnSetFocus(BOOL fForeground) {
  if (!fForeground) {
    shift_pressed_ = false;
    // 失去前台焦点：清组合，防止残留
    ResetComposition(active_context_);
  }
  return S_OK;
}

STDMETHODIMP FocusTextInputProcessor::OnTestKeyDown(ITfContext* context, WPARAM wp,
                                                     LPARAM lp,
                                                     BOOL* pfEaten) {
  if (pfEaten == nullptr) return E_POINTER;
  if (HostDisablesKeyboard(context)) {
    shift_pressed_ = false;
    if (active_context_ || candidate_window_.visible()) ResetComposition(active_context_);
    *pfEaten = FALSE;
    return S_OK;
  }
  if (session_ && context) {
    auto outcome = std::make_shared<LearningScopeOutcome>();
    auto result = std::make_shared<EditSessionResult>();
    RunEditSession(client_id_, context,
                   std::make_unique<LearningScopeTask>(context, outcome), result,
                   EditSessionMode::kSync, EditSessionAccess::kRead);
    if (outcome->password) {
      shift_pressed_ = false;
      if (active_context_ || candidate_window_.visible()) ResetComposition(active_context_);
      *pfEaten = FALSE;
      return S_OK;
    }
  }

  // Shift 单按跟踪：这里只记录「按下了 Shift」，是否算单按由 keyup 判定。
  //
  // ⚠️ 非 Shift 键必须在这里就清标记（2026-10-26 修）：
  //    原实现只在 DoKey 里清，而 DoKey 由 OnKeyDown 触发；英文模式下
  //    字母键 pfEaten=FALSE，宿主不会再发 OnKeyDown → 标记残留 →
  //    松 Shift 被误判为「单按」→ 打一个大写字母就切了中英。
  if (wp == VK_SHIFT || wp == VK_LSHIFT || wp == VK_RSHIFT) {
    if ((lp & (1L << 30)) == 0) {
      shift_pressed_ = (::GetKeyState(VK_CONTROL) & 0x8000) == 0 &&
                       (::GetKeyState(VK_MENU) & 0x8000) == 0;
    }
    ProbeLog("shift-test-down", static_cast<unsigned>(wp));
    *pfEaten = TRUE;
    return S_OK;
  } else {
    shift_pressed_ = false;
  }

  const InputKey key = InputKey::FromSystemState(
      static_cast<UINT>(wp), static_cast<uint32_t>((lp >> 16) & 0xff),
      (lp & (1L << 24)) != 0);
  const KeyIntent intent = ClassifyKey(key);
  if (IsDirectNumericKey(key, session_ && session_->has_composition())) {
    *pfEaten = FALSE;
    return S_OK;
  }
  if (wp == VK_BACK && context && session_ && !ascii_mode_ && !session_->has_composition() &&
      !(key.mods & (kModCtrl | kModAlt))) {
    // 只读探测：结果在同一帧内消费，任务按值持有 context 与结果槽。
    auto outcome = std::make_shared<PairProbeOutcome>();
    RunEditSession(client_id_, context,
                   std::make_unique<BackspacePairProbeTask>(context, outcome),
                   nullptr, EditSessionMode::kSync, EditSessionAccess::kRead);
    if (outcome->handled) { *pfEaten = TRUE; return S_OK; }
  }
  if (state_.load(std::memory_order_relaxed) == CompositionState::kComposing &&
      !(key.mods & (kModCtrl | kModAlt)) && (wp == VK_UP || wp == VK_DOWN || wp == VK_LEFT || wp == VK_RIGHT)) {
    *pfEaten = TRUE;
    return S_OK;
  }
  if (intent != KeyIntent::kNone && !probe_test_key_seen_) {
    probe_test_key_seen_ = true;
    ProbeLog("test-key", static_cast<unsigned>(wp));
  }

  // ⚠️ 这里**不再**初始化引擎。引擎在 ActivateEx 里准备；
  //    若尚未就绪，本轮按键交还宿主，避免「吃掉键却什么也不产出」。
  //
  // 英文模式同理：直接交还宿主，由控件自己插入字符。
  // 为什么不靠 librime 的 ascii_mode 选项：当前 focus 方案的 processors
  // 里没有 ascii_composer，set_option 没有任何消费者，切了等于没切。
  // 直通还有一个好处 —— 英文模式下的输入行为与系统原生完全一致。
  //
  // ⚠️ 「吃不吃」必须用 EngineWillHandle 这个**唯一判据**，
  //    它在 DoKey 里被再判一次；两处不一致 = 键被静默吞掉。
  *pfEaten = (session_ != nullptr && !ascii_mode_ &&
      (EngineWillHandle(intent) || (wp >= '0' && wp <= '9' && !(key.mods & (kModCtrl | kModAlt | kModShift)))))
                 ? TRUE
                 : FALSE;
  return S_OK;
}

STDMETHODIMP FocusTextInputProcessor::OnTestKeyUp(ITfContext*, WPARAM wp,
                                                   LPARAM, BOOL* pfEaten) {
  if (pfEaten == nullptr) return E_POINTER;
  // 单按 Shift 才吃 keyup；带组合键的 Shift 必须交还宿主。
  if (wp == VK_SHIFT || wp == VK_LSHIFT || wp == VK_RSHIFT) {
    ProbeLog("shift-test-up", shift_pressed_ ? 1u : 0u);
    *pfEaten = shift_pressed_ ? TRUE : FALSE;
    return S_OK;
  }
  *pfEaten = FALSE;
  return S_OK;
}

STDMETHODIMP FocusTextInputProcessor::OnKeyDown(ITfContext* pic, WPARAM wp,
                                                LPARAM lp, BOOL* pfEaten) {
  if (pfEaten == nullptr) return E_POINTER;
  if (HostDisablesKeyboard(pic)) {
    shift_pressed_ = false;
    if (active_context_ || candidate_window_.visible()) ResetComposition(active_context_);
    *pfEaten = FALSE;
    return S_OK;
  }
  if (session_ && pic) {
    // 学习许可：只读探测，密码/私有域不学习。同样是任务化调用，
    // 不再就地 new 一个 ITfEditSession 实现。
    auto outcome = std::make_shared<LearningScopeOutcome>();
    auto result = std::make_shared<EditSessionResult>();
    RunEditSession(client_id_, pic,
                   std::make_unique<LearningScopeTask>(pic, outcome), result,
                   EditSessionMode::kSync, EditSessionAccess::kRead);
    if (outcome->password) {
      shift_pressed_ = false;
      if (active_context_ || candidate_window_.visible()) ResetComposition(active_context_);
      *pfEaten = FALSE;
      return S_OK;
    }
    const bool learning = result->accepted() && SUCCEEDED(result->apply) && outcome->allowed;
    session_->SetOption("learning_enabled", learning);
    // 十位=判定来源，个位=是否允许学习；只在变化时落一行，避免按键刷屏。
    const unsigned scope_state = outcome->source * 10u + (learning ? 1u : 0u);
    if (scope_state != last_learning_scope_state_) {
      last_learning_scope_state_ = scope_state;
      RefreshHostIdentityIfChanged();
      ProbeLog("learning-scope", scope_state, !learning);
    }
  }
  // Own both halves of Shift; do not send a modifier to the text engine.
  if (wp == VK_SHIFT || wp == VK_LSHIFT || wp == VK_RSHIFT) {
    if (pfEaten == nullptr) return E_POINTER;
    // Some hosts deliver actual key callbacks without the test callbacks.
    if ((lp & (1L << 30)) == 0) {
      shift_pressed_ = (::GetKeyState(VK_CONTROL) & 0x8000) == 0 &&
                       (::GetKeyState(VK_MENU) & 0x8000) == 0;
    }
    ProbeLog("shift-key-down", static_cast<unsigned>(wp));
    *pfEaten = TRUE;
    return S_OK;
  }
  shift_pressed_ = false;
  if (!probe_key_down_seen_) {
    probe_key_down_seen_ = true;
    ProbeLog("key-down", static_cast<unsigned>(wp));
  }
  // 只有这里可以修改引擎和编辑控件状态。
  return DoKey(pic, wp, lp, pfEaten);
}

STDMETHODIMP FocusTextInputProcessor::OnKeyUp(ITfContext* pic, WPARAM wp,
                                              LPARAM, BOOL* pfEaten) {
  if (pfEaten != nullptr) *pfEaten = FALSE;

  // 单按 Shift 切换中英：按下与抬起之间没有插入任何其它键才算。
  if (wp == VK_SHIFT || wp == VK_LSHIFT || wp == VK_RSHIFT) {
    const bool alone = shift_pressed_;
    ProbeLog("shift-key-up", alone ? 1u : 0u);
    shift_pressed_ = false;
    if (alone) {
      ToggleAsciiMode(pic);
      if (pfEaten != nullptr) *pfEaten = TRUE;
      eaten_keys_.fetch_add(1, std::memory_order_relaxed);
    }
  }
  return S_OK;
}

STDMETHODIMP FocusTextInputProcessor::OnPreservedKey(ITfContext*, REFGUID,
                                                    BOOL* pfEaten) {
  if (pfEaten != nullptr) *pfEaten = FALSE;
  return S_OK;
}

// ---------------------------------------------------------------------------
// 「引擎会不会吃这个键」—— OnTestKeyDown 与 DoKey 必须共用这一个判断
//
// ⚠️ TSF 的键路由是两阶段：
//    OnTestKeyDown 先回答「这个键归不归输入法」，返回 TRUE 的键**不再交给应用**，
//    随后 OnKeyDown 才真正处理。两个阶段答案不一致时，键就凭空消失。
//
//    2026-10-26 用户反馈「删除键有一定概率无效」的根因就在这里：
//    旧实现只看「有会话 && 非英文模式」就返回 TRUE，而**空组合**时
//    librime 的 Backspace / 空格 / 数字 / Esc 全部返回 kNoop
//    （gear/editor.cc:51 `if (ctx->IsComposing())` —— 空组合时整段 keymap 跳过，
//      只有可打印字符会交给 char_handler）。
//    于是测试阶段说「我吃」，处理阶段却「我不吃」→ 删除键被静默吞掉。
//    「一定概率」= 取决于按键当下有没有拼音串。
//
//    判据因此只有一条：除字母/标点（一定会开新组合）外，其余键只在组合态接管。
// ---------------------------------------------------------------------------
bool FocusTextInputProcessor::EngineWillHandle(KeyIntent intent) const {
  return EngineHandlesIntent(
      intent, state_.load(std::memory_order_relaxed) ==
                  CompositionState::kComposing);
}

HRESULT FocusTextInputProcessor::DoKey(ITfContext* context, WPARAM wp,
                                       LPARAM lp, BOOL* pfEaten) {
  if (pfEaten != nullptr) *pfEaten = FALSE;

  const InputKey key = InputKey::FromSystemState(
      static_cast<UINT>(wp), static_cast<uint32_t>((lp >> 16) & 0xff),
      (lp & (1L << 24)) != 0);
  const UINT vkey = key.vkey;
  if (IsDirectNumericKey(key, session_ && session_->has_composition())) return S_OK;
  if (!ascii_mode_ && context && session_ && !session_->has_composition() &&
      !(key.mods & (kModCtrl | kModAlt))) {
    const auto character = AnalyzeKey(key).codepoint;
    wchar_t closing = 0;
    switch (character) {
      case '"': closing = L'”'; break;
      case '\'': closing = L'’'; break;
      case '>': closing = L'》'; break;
      case ')': closing = L'）'; break;
      case ']': closing = L'】'; break;
    }
    if (vkey == VK_BACK || closing) {
      auto outcome = std::make_shared<PairProbeOutcome>();
      RunEditSession(
          client_id_, context,
          std::make_unique<PairPunctuationTask>(context, vkey, closing, outcome),
          nullptr, EditSessionMode::kSync, EditSessionAccess::kReadWrite);
      if (outcome->handled) { if (pfEaten) *pfEaten = TRUE; return S_OK; }
    }
  }
  if (session_ && session_->has_composition() && !(key.mods & (kModCtrl | kModAlt))) {
    if(vkey == VK_LEFT || vkey == VK_RIGHT) {
      session_->ProcessInputKey(key);
      UpdateComposition(context, session_->CompositionText());
      PositionCandidateWindow(context);
      if(pfEaten) *pfEaten=TRUE;
      return S_OK;
    }
    // 上下方向键只在当前页里换行。PageUp/PageDown 交给引擎，
    // 与方案里的翻页绑定一致，不能停在这一页的行滚动上。
    if (vkey == VK_DOWN || vkey == VK_UP) {
      candidate_window_.MoveRow(vkey == VK_DOWN ? 1 : -1);
      PositionCandidateWindow(context);
      if (pfEaten) *pfEaten = TRUE;
      return S_OK;
    }
    const auto preedit = session_->CompositionText();
    const bool numeric = !preedit.empty() && preedit.find_first_not_of(L"0123456789.+-*/() ") == std::wstring::npos;
    if (!numeric && !session_->is_literal_composition() &&
        vkey >= '1' && vkey <= '9' && !(key.mods & kModShift)) {
      RememberContext(context);
      candidate_window_.PickByDisplayIndex(vkey-'0');
      if (pfEaten) *pfEaten = TRUE;
      return S_OK;
    }
    if (!session_->is_literal_composition() && vkey == VK_SPACE &&
        !(key.mods & kModShift)) {
      RememberContext(context);
      OnCandidatePicked(candidate_model_.highlighted_page_index());
      if (pfEaten) *pfEaten = TRUE;
      return S_OK;
    }
  }

  // 任何非 Shift 键都会取消「单按 Shift」的资格（Shift+A 是组合，不是切换）。
  if (vkey != VK_SHIFT && vkey != VK_LSHIFT && vkey != VK_RSHIFT) {
    shift_pressed_ = false;
  }

  const KeyIntent intent = ClassifyKey(key);

  key_events_.fetch_add(1, std::memory_order_relaxed);

  // 隐私：只记键码与意图，不记字符。
  KeyTag tag;
  tag.vkey = vkey;
  tag.modifiers = key.mods;
  LogKeyEvent(kLogComp, tag, intent == KeyIntent::kNone ? "pass" : "handle");

  if (intent == KeyIntent::kNone && !(vkey >= '0' && vkey <= '9' && !(key.mods & (kModCtrl | kModAlt | kModShift)))) {
    return S_OK;  // 不吃掉，交给后续处理
  }

  // 中英切换不依赖引擎，即使引擎未就绪也要能切。
  if (intent == KeyIntent::kToggleChinese) {
    ToggleAsciiMode(context);
    if (pfEaten != nullptr) *pfEaten = TRUE;
    eaten_keys_.fetch_add(1, std::memory_order_relaxed);
    return S_OK;
  }

  // 英文模式：一个键都不吃，全部交还宿主（见 OnTestKeyDown 处的说明）。
  if (ascii_mode_) {
    return S_OK;
  }

  // 与 OnTestKeyDown 用**同一个**判据。测试阶段没吃的键，这里也绝不能吃；
  // 测试阶段吃了的键，这里必须吃掉（否则应用会收到一个本该被消费的键）。
  if (!EngineWillHandle(intent) && !(vkey >= '0' && vkey <= '9' && !(key.mods & (kModCtrl | kModAlt | kModShift)))) {
    return S_OK;
  }

  // 无会话时绝不能吃键，否则用户完全无法打字。
  if (session_ == nullptr) {
    if (intent == KeyIntent::kCancel) {
      ResetComposition(context);
      if (pfEaten != nullptr) *pfEaten = TRUE;
      return S_OK;
    }
    return S_OK;
  }

  auto result = [&] {
    ProbeDuration duration("perf-key-engine-ms");
    return session_->ProcessInputKey(key);
  }();
  if (!result.ok()) {
    errors_.fetch_add(1, std::memory_order_relaxed);
    FOCUS_LOG_ERROR(kLogComp, "引擎处理失败");
    return S_OK;  // 失败也不吃键，保证可用性
  }

  const KeyResult& kr = result.value();
  switch (kr.action) {
    case KeyAction::kCommit: {
      ProbeLog("commit", static_cast<unsigned>(kr.commit_text.size()));
      std::wstring paired = kr.commit_text;
      if (!paired.empty() && !session_->is_literal_composition()) {
        const std::wstring opens = L"“‘《（【「『";
        const std::wstring closes = L"”’》）】」』";
        const auto at = opens.find(paired.back());
        if (at != std::wstring::npos) paired.push_back(closes[at]);
      }
      const auto committed = FinishComposition(context, paired);
      session_->AcknowledgeHostCommit(SUCCEEDED(committed));
      if (FAILED(committed)) {
        RestoreAfterFailedCommit(context);
        return S_OK;
      }
      if (session_->has_composition()) {
        UpdateComposition(context, session_->CompositionText());
        state_.store(CompositionState::kComposing, std::memory_order_relaxed);
        SyncCandidates(context);
        if (pfEaten != nullptr) *pfEaten = TRUE;
        eaten_keys_.fetch_add(1, std::memory_order_relaxed);
        return S_OK;
      }
      state_.store(CompositionState::kIdle, std::memory_order_relaxed);
      candidate_model_.Clear();
      candidate_window_.Show(false);
      if (pfEaten != nullptr) *pfEaten = TRUE;
      eaten_keys_.fetch_add(1, std::memory_order_relaxed);
      return S_OK;

    }
    case KeyAction::kCancel:
      ResetComposition(context);
      if (pfEaten != nullptr) *pfEaten = TRUE;
      eaten_keys_.fetch_add(1, std::memory_order_relaxed);
      return S_OK;

    case KeyAction::kProcess: {
      // 先把拼音写进文档（组合态），再按组合末尾定位候选窗。
      const std::wstring composition = session_->CompositionText();
      if (!composition.empty()) {
        UpdateComposition(context, composition);
        state_.store(CompositionState::kComposing,
                     std::memory_order_relaxed);
      } else if (composition_ != nullptr) {
        CancelComposition(context);
        state_.store(CompositionState::kIdle, std::memory_order_relaxed);
      }
      SyncCandidates(context);
      if (pfEaten != nullptr) *pfEaten = TRUE;
      eaten_keys_.fetch_add(1, std::memory_order_relaxed);
      return S_OK;
    }

    case KeyAction::kError:
      errors_.fetch_add(1, std::memory_order_relaxed);
      return S_OK;  // 不吃键，让用户仍能正常打字

    case KeyAction::kIgnored:
    default:
      // 到这里说明两件事同时成立：① 测试阶段已经把这个键吃掉了
      // （否则不会走到 DoKey）；② 引擎没接。
      // 不补一刀，这个字符就凭空消失。所以对可打印字符直接插入原文，
      // 效果等同「交还给应用」。只处理 kAppendPinyin，其余同上。
      if (intent == KeyIntent::kAppendPinyin) {
        const uint32_t codepoint = AnalyzeKey(key).codepoint;
        if (codepoint >= 0x20 && codepoint != 0x7f) {
          const std::wstring text(1, static_cast<wchar_t>(codepoint));
          InsertText(context, text);
          if (pfEaten != nullptr) *pfEaten = TRUE;
          eaten_keys_.fetch_add(1, std::memory_order_relaxed);
        }
      }
      return S_OK;
  }
}

// ---------------------------------------------------------------------------
// 组合态（ITfComposition）
// ---------------------------------------------------------------------------

HRESULT FocusTextInputProcessor::UpdateComposition(ITfContext* context,
                                                   const std::wstring& text) {
  if (context == nullptr) return E_INVALIDARG;

  // ⚠️ text 按值拷进任务：改造前是 [&text] 捕获引用，异步执行时必然悬空。
  //    cursor 同理按值传，避免任务回调处理器成员（处理器可能已销毁）。
  auto outcome = std::make_shared<CompositionUpdateOutcome>();
  auto result = std::make_shared<EditSessionResult>();
  const uint32_t cursor =
      session_ != nullptr ? session_->CompositionCursor() : 0;
  const bool ran = RunEditSession(
      client_id_, context,
      std::make_unique<CompositionUpdateTask>(context, composition_, text,
                                              cursor, this, outcome),
      result, EditSessionMode::kSync, EditSessionAccess::kReadWrite);

  // 会话内新建的组合在此接管所有权（ComRef::release 转移引用）。
  if (outcome->created) {
    if (composition_ != nullptr) composition_->Release();
    composition_ = outcome->created.release();
    BumpGeneration();
  }

  if (!ran) return E_FAIL;
  return outcome->set_text;
}

HRESULT FocusTextInputProcessor::FinishComposition(ITfContext* context,
                                                   const std::wstring& text) {
  if (context == nullptr) return E_INVALIDARG;

  // 没有组合时退回直接插入（例如引擎直接给出上屏文本的场景）。
  if (composition_ == nullptr) {
    if (text.empty()) return S_OK;
    return InsertText(context, text);
  }

  ITfComposition* composition = composition_;
  // 先摘掉成员引用：EndComposition 可能同步触发 OnCompositionTerminated，
  // 那时不能再把它当成「仍存活」的组合去 Release 一次。
  composition_ = nullptr;
  BumpGeneration();

  // 组合引用交给任务（ComRef 自持），文本按值拷入；执行结束随任务析构释放。
  auto outcome = std::make_shared<CompositionEndOutcome>();
  auto result = std::make_shared<EditSessionResult>();
  const bool ran = RunEditSession(
      client_id_, context,
      std::make_unique<CompositionFinishTask>(context, composition, text,
                                              outcome),
      result, EditSessionMode::kSync, EditSessionAccess::kReadWrite);
  composition->Release();  // 交还本函数持有的那份引用

  ProbeLog("composition-end", static_cast<unsigned>(outcome->set_text),
           FAILED(outcome->set_text));
  if (!ran) return E_FAIL;
  return outcome->set_text;
}

void FocusTextInputProcessor::CancelComposition(ITfContext* context) {
  if (composition_ == nullptr) return;

  ITfComposition* composition = composition_;
  composition_ = nullptr;
  BumpGeneration();

  auto result = std::make_shared<EditSessionResult>();
  const bool ran = RunEditSession(
      client_id_, context,
      std::make_unique<CompositionCancelTask>(context, composition), result,
      EditSessionMode::kSync, EditSessionAccess::kReadWrite);
  composition->Release();
  ProbeLog("composition-cancel", ran ? 1u : 0u, !ran);
}

void FocusTextInputProcessor::ReleaseComposition() {
  if (composition_ != nullptr) {
    composition_->Release();
    composition_ = nullptr;
  }
}

void FocusTextInputProcessor::RestoreAfterFailedCommit(ITfContext* context) {
  ProbeLog("commit-failed", 0, true);
  // 引擎侧 AcknowledgeHostCommit(false) 已经把原码重新喂回去，组合还在，
  // 文档里也必须有对应的组合串，否则候选窗会挂在一个没有组合的文档上。
  if (session_ != nullptr && session_->has_composition() && context != nullptr) {
    const std::wstring text = session_->CompositionText();
    if (!text.empty() && SUCCEEDED(UpdateComposition(context, text))) {
      state_.store(CompositionState::kComposing, std::memory_order_relaxed);
      SyncCandidates(context);
      return;
    }
  }
  state_.store(CompositionState::kIdle, std::memory_order_relaxed);
  candidate_model_.Clear();
  candidate_window_.Show(false);
}

void FocusTextInputProcessor::ToggleAsciiMode(ITfContext* context) {
  if (!ascii_mode_ && session_ != nullptr && session_->has_composition()) {
    const std::wstring pending = session_->CompositionText();
    const auto committed = FinishComposition(context, pending);
    session_->AcknowledgeHostCommit(SUCCEEDED(committed));
    // 原文没进文档就不切模式：组合留在原地，用户还能继续改。
    if (FAILED(committed)) {
      RestoreAfterFailedCommit(context);
      return;
    }
  }
  ascii_mode_ = !ascii_mode_;
  if (session_ != nullptr) {
    session_->SetOption("ascii_mode", ascii_mode_);
  }
  // 语言栏「中/英」必须与真实模式同步，否则按钮显示会和实际行为打架。
  lang_bar_.SetAsciiMode(ascii_mode_);
  UpdateConversionCompartment();
  ProbeLog("toggle-ascii", ascii_mode_ ? 1u : 0u);
  // 原文成功提交后再清理引擎组合。
  ResetComposition(context);
}

// ---------------------------------------------------------------------------
// 候选窗同步与定位
// ---------------------------------------------------------------------------

void FocusTextInputProcessor::RememberContext(ITfContext* context) {
  if (context == active_context_) return;
  if (context != nullptr) context->AddRef();
  ITfContext* previous = active_context_;
  const DWORD previous_cookie = layout_cookie_;
  active_context_ = context;
  layout_cookie_ = TF_INVALID_COOKIE;
  pending_layout_generation_ = 0;
  if (previous != nullptr) {
    ITfSource* source = nullptr;
    if (previous_cookie != TF_INVALID_COOKIE &&
        SUCCEEDED(previous->QueryInterface(IID_PPV_ARGS(&source)))) {
      source->UnadviseSink(previous_cookie);
      source->Release();
    }
    previous->Release();
  }
  if (context != nullptr) {
    ITfSource* source = nullptr;
    if (SUCCEEDED(context->QueryInterface(IID_PPV_ARGS(&source)))) {
      source->AdviseSink(IID_ITfTextLayoutSink,
                         static_cast<ITfTextLayoutSink*>(this), &layout_cookie_);
      source->Release();
    }
  }
}

STDMETHODIMP FocusTextInputProcessor::OnLayoutChange(
    ITfContext* context, TfLayoutCode code, ITfContextView*) {
  if (code != TF_LC_CHANGE || context != active_context_ ||
      pending_layout_generation_ == 0 ||
      pending_layout_generation_ != generation_->current() ||
      !candidate_window_.visible()) {
    return S_OK;
  }
  pending_layout_generation_ = 0;
  PositionCandidateWindow(context);
  return S_OK;
}

// 把一次定位诊断写成日志。
//
// 成功路径沿用旧标签（caret-from-text-ext / caret-clipped），保持与历史日志
// 可对比；失败路径写**一个原因标签 + 一条决策**，再按需补原始 HRESULT。
// 之所以不把 HRESULT 塞进原因标签：同一个 "notext" 下可能是 NOLAYOUT、
// TF_E_NOLOCK 或 E_NOTIMPL，混在一起就又回到了靠猜的状态。
void FocusTextInputProcessor::LogCaretDiagnostics(const CaretDiagnostics& d) {
  // 先并入累计：只动内存计数，不产生 I/O（真实使用的成功率靠它算分母）。
  AccumulateCaretTally(&caret_tally_, d);
  FlushCaretTallyIfDue(false);

  if (d.reason == CaretFailureReason::kNone) {
    ProbeLog(d.status == CaretProbeStatus::kClipped ? "caret-clipped"
                                                    : "caret-from-text-ext",
             1);
    return;
  }
  ProbeLog(CaretDiagnosticTag(d.reason), static_cast<unsigned>(d.ext_hr), true);
  if (d.view_hr != S_OK) {
    ProbeLog("caret-hr-view", static_cast<unsigned>(d.view_hr));
  }
  if (d.selection_hr != S_OK) {
    ProbeLog("caret-hr-select", static_cast<unsigned>(d.selection_hr));
  }
  if (d.ext_hr != S_OK) {
    ProbeLog("caret-hr-ext", static_cast<unsigned>(d.ext_hr));
  }
  // 会话拒绝时 RequestEditSession 返回 S_OK，真正的拒绝码在 *phrSession。
  // 两个都记：先记会话码（有信息量的那个），没有退回请求码。
  if (d.session_hr != S_OK) {
    ProbeLog("caret-hr-session", static_cast<unsigned>(d.session_hr));
  } else if (d.request_hr != S_OK) {
    ProbeLog("caret-hr-session", static_cast<unsigned>(d.request_hr));
  }
  ProbeLog("caret-decision", static_cast<unsigned>(d.decision));
  ProbeLog("caret-source", static_cast<unsigned>(d.source));
  // 窗口此前是否已显示：决定"保持原位"与"首次兜底"的分界，必须留痕。
  ProbeLog("caret-visible", d.window_visible ? 1u : 0u);
}

void FocusTextInputProcessor::FlushCaretTallyIfDue(bool force) {
  constexpr ULONGLONG kIntervalMs = 30000;
  const ULONGLONG now = ::GetTickCount64();
  if (!force && caret_tally_ms_ != 0 && now - caret_tally_ms_ < kIntervalMs) {
    return;
  }
  caret_tally_ms_ = now;
  if (caret_tally_.attempts == 0) return;
  ProbeCaretTally(caret_tally_);
  // 区间清零：一行 = 这 30 秒内的计数，时间上可与其他日志对齐。
  caret_tally_ = CaretTally();
}

bool FocusTextInputProcessor::PositionCandidateWindow(ITfContext* context) {
  // 定位本身全部交给 CaretPositioner：探测 → 分类 → 决策 → 回退。
  // 这里只负责"把结果写成日志"和"把窗口挪过去"，不再承载判断逻辑。
  const bool window_visible = candidate_window_.visible();
  CaretPolicy policy;  // 默认值 = 阶段一确定的行为（接受 clipped 矩形）
  const CaretDiagnostics d =
      ResolveCaretAnchor(context, composition_, client_id_, window_visible,
                         policy, &SystemCaretFallback());
  pending_layout_generation_ =
      d.reason == CaretFailureReason::kNoLayout ||
              d.reason == CaretFailureReason::kSessionRejected
          ? generation_->current()
          : 0;
  LogCaretDiagnostics(d);

  if (d.decision == CaretDecision::kKeepCurrent ||
      d.decision == CaretDecision::kTryFallback) {
    // 窗口已显示、锚点暂时不可用：保持原位。
    // 「宁可不动，不要跳位」—— 这是阶段一修复的核心，不因为加了诊断而改变。
    return true;
  }
  if (d.decision == CaretDecision::kHide) {
    // context 已不在文档栈上：留下的候选窗就是过时的残窗。
    HideCandidates("caret-context-lost");
    return false;
  }
  candidate_window_.PositionAtCaret(d.rect, WindowPlacement::kAuto);
  return true;
}

void FocusTextInputProcessor::SyncCandidates(ITfContext* context) {
  ProbeDuration duration("perf-candidate-sync-ms");
  // 宿主身份：只在"前台窗口换了进程"时真正查询一次（内部 1.5 秒节流），
  // 热路径上只有一次 GetForegroundWindow —— 不做每键进程查询。
  RefreshHostIdentityIfChanged();
  if (session_ == nullptr) return;
  candidate_model_.UpdateFromSnapshot(EngineSnapshotBuilder::Build(*session_));
  if (!candidate_model_.visible() || candidate_model_.empty()) {
    candidate_window_.Show(false);
    return;
  }
  // 组合已结束（或从未建立）：即使引擎侧还留着候选快照，也不能把窗口挂在
  // 屏幕上——那是"过时的候选窗"。唯一合法的显示前提是有活动组合。
  if (composition_ == nullptr &&
      state_.load(std::memory_order_relaxed) != CompositionState::kComposing) {
    HideCandidates("candidate-stale-no-composition");
    return;
  }
  RememberContext(context);
  if (!candidate_window_.alive()) {
    // owner 传 nullptr：候选窗是 TOPMOST 弹出窗，挂到宿主 HWND 上会被
    // 宿主销毁/隐藏连带带走，表现为「候选窗时有时无」。
    if (!candidate_window_.Create(ModuleInstance(), nullptr)) {
      ProbeLog("candidate-window-create",
               static_cast<unsigned>(::GetLastError()), true);
      return;
    }
    candidate_window_.SetSink(this);
  }
  candidate_window_.SetViewModel(&candidate_model_, false);
  if (!PositionCandidateWindow(context)) return;
  candidate_window_.SyncVisibility();
}

void FocusTextInputProcessor::OnCandidatePicked(uint32_t page_index) {
  if (session_ == nullptr || active_context_ == nullptr) return;
  std::vector<size_t> skipped;
  for(size_t i=0;i<page_index;++i) {
    RECT rect{}; if(candidate_window_.CandidateRect(i,&rect)) skipped.push_back(i);
  }
  const auto selected = session_->SelectVisibleCandidate(page_index,skipped);
  if (!selected.ok()) return;
  if (session_->has_composition()) {
    if (FAILED(UpdateComposition(active_context_, session_->CompositionText()))) return;
    state_.store(CompositionState::kComposing, std::memory_order_relaxed);
    SyncCandidates(active_context_);
    return;
  }
  const auto committed = FinishComposition(active_context_, selected.value());
  session_->AcknowledgeHostCommit(SUCCEEDED(committed));
  if (FAILED(committed)) {
    RestoreAfterFailedCommit(active_context_);
    return;
  }
  candidate_model_.Clear();
  candidate_window_.Show(false);
  state_.store(CompositionState::kIdle, std::memory_order_relaxed);
}

void FocusTextInputProcessor::OnPageRequested(bool next) {
  if (session_ == nullptr) return;
  if (next ? session_->NextPage() : session_->PrevPage()) {
    SyncCandidates(active_context_);
  }
}

void FocusTextInputProcessor::OnSettingsRequested() {
  HandleMenuCommand(kMenuSettings);
}

// ---------------------------------------------------------------------------
// 任务栏「中/英」指示
// ---------------------------------------------------------------------------
//
// 任务栏输入法格子里那个「中」/「英」，读的是 TSF 的
// GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION 隔间值：
//   TF_CONVERSIONMODE_NATIVE (1)       → 中文
//   TF_CONVERSIONMODE_ALPHANUMERIC (0) → 英文
// 微软拼音、微信输入法都是这么做的。这不是自绘窗口，也不是语言栏条目 ——
// 语言栏条目在 Win8+ 只认 GUID_LBI_INPUTMODE，且系统未必画在任务栏上。
void FocusTextInputProcessor::UpdateConversionCompartment() {
  if (thread_mgr_ == nullptr) return;

  ITfCompartmentMgr* mgr = nullptr;
  HRESULT hr = thread_mgr_->QueryInterface(
      IID_ITfCompartmentMgr, reinterpret_cast<void**>(&mgr));
  if (FAILED(hr) || mgr == nullptr) {
    ProbeLog("compartment-no-mgr", static_cast<unsigned>(hr), true);
    return;
  }

  ITfCompartment* compartment = nullptr;
  hr = mgr->GetCompartment(GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION,
                           &compartment);
  if (FAILED(hr) || compartment == nullptr) {
    ProbeLog("compartment-missing", static_cast<unsigned>(hr), true);
    mgr->Release();
    return;
  }

  VARIANT value;
  ::VariantInit(&value);
  value.vt = VT_I4;
  value.lVal = ascii_mode_ ? TF_CONVERSIONMODE_ALPHANUMERIC
                           : TF_CONVERSIONMODE_NATIVE;
  const HRESULT set = compartment->SetValue(client_id_, &value);
  ::VariantClear(&value);
  ProbeLog("compartment-set", static_cast<unsigned>(set), FAILED(set));

  compartment->Release();
  mgr->Release();
}

// ---------------------------------------------------------------------------
// ILangBarSink
// ---------------------------------------------------------------------------
void FocusTextInputProcessor::OnLangBarToggleMode() {
  // 语言栏点击与 Shift 单按走同一条路径，避免两套状态。
  ToggleAsciiMode(active_context_);
  ProbeLog("langbar-toggle", ascii_mode_ ? 1u : 0u);
}

void FocusTextInputProcessor::OnLangBarContextMenu(POINT screen_point) {
  // 兜底路径：自己弹菜单（系统没走 InitMenu 时才用得上）。
  HandleMenuCommand(ShowFocusContextMenu(screen_point));
}

void FocusTextInputProcessor::OnLangBarMenuCommand(unsigned id) {
  // 系统菜单路径：系统负责画，我们只收结果。
  HandleMenuCommand(id);
}

// ---------------------------------------------------------------------------
// 右键菜单命令
// ---------------------------------------------------------------------------
void FocusTextInputProcessor::HandleMenuCommand(unsigned command) {
  switch (command) {
    case kMenuCustomizeToolbar:
    case kMenuHelp:
    case kMenuSettings:
    case kMenuAbout:
    case kMenuQuickTransfer: {
      const wchar_t* arguments = command == kMenuSettings ? L"--page settings" :
          command == kMenuAbout ? L"--page about" :
          command == kMenuHelp ? L"--page help" :
          command == kMenuCustomizeToolbar ? L"--page toolbar" : L"--page files";
      wchar_t local_app_data[32768] = {};
      const DWORD length = ::GetEnvironmentVariableW(
          L"ProgramFiles", local_app_data, 32768);
      if (length == 0 || length >= 32768) break;
      const std::wstring executable = ManagementExecutable();
      if (!ManagementBundleReady(executable) ||
          reinterpret_cast<INT_PTR>(::ShellExecuteW(
              nullptr, L"open", executable.c_str(), arguments, nullptr,
              SW_SHOWNORMAL)) <= 32) {
        ::MessageBoxW(nullptr, L"输入法管理组件无法打开，请更新专注输入法。",
                      L"专注输入法", MB_OK | MB_ICONWARNING);
      }
      break;
    }
    default:
      break;
  }
  ProbeLog("menu-dispatch", command);
}

HRESULT FocusTextInputProcessor::InsertText(ITfContext* context,
                                            const std::wstring& text) {
  if (context == nullptr || text.empty()) return E_INVALIDARG;

  // TSF 要求所有文本修改发生在读写编辑会话内。
  // 文本按值拷进任务（原实现 [&text] 捕获引用，改异步就会悬空）。
  auto outcome = std::make_shared<InsertOutcome>();
  const bool ok = RunEditSession(
      client_id_, context,
      std::make_unique<InsertTextTask>(context, text, outcome), nullptr,
      EditSessionMode::kSync, EditSessionAccess::kReadWrite);

  if (!ok || !outcome->inserted) {
    ProbeLog("insert-failed", 0, true);
    FOCUS_LOG_ERROR(kLogComp, "文字提交失败");
    errors_.fetch_add(1, std::memory_order_relaxed);
    return E_FAIL;
  }
  return S_OK;
}

void FocusTextInputProcessor::ResetComposition(ITfContext* context) {
  if (session_ != nullptr) {
    session_->CancelComposition();
  }
  state_.store(CompositionState::kIdle, std::memory_order_relaxed);
  candidate_model_.Clear();
  candidate_window_.Show(false);
  // 组合已废弃：此前发出的编辑请求即使迟到执行，也必须放弃写入。
  BumpGeneration();

  if (context != nullptr) {
    CancelComposition(context);
  } else {
    ReleaseComposition();
  }
  RememberContext(nullptr);
}

uint64_t FocusTextInputProcessor::BumpGeneration() {
  pending_layout_generation_ = 0;
  return generation_ != nullptr ? generation_->Bump() : 0;
}

void FocusTextInputProcessor::HideCandidates(const char* reason) {
  if (candidate_window_.visible()) {
    ProbeLog(reason, 0);
  }
  candidate_window_.Show(false);
}

// ---------------------------------------------------------------------------
// ITfThreadMgrEventSink
// ---------------------------------------------------------------------------

STDMETHODIMP FocusTextInputProcessor::OnInitDocumentMgr(ITfDocumentMgr*) {
  return S_OK;
}

STDMETHODIMP FocusTextInputProcessor::OnUninitDocumentMgr(ITfDocumentMgr*) {
  return S_OK;
}

STDMETHODIMP FocusTextInputProcessor::OnSetFocus(ITfDocumentMgr*,
                                                 ITfDocumentMgr*) {
  // 焦点切换必须清组合态
  ResetComposition(active_context_);
  return S_OK;
}

STDMETHODIMP FocusTextInputProcessor::OnPushContext(ITfContext*) { return S_OK; }

STDMETHODIMP FocusTextInputProcessor::OnPopContext(ITfContext* pic) {
  ResetComposition(pic);
  return S_OK;
}

// ---------------------------------------------------------------------------
// ITfCompositionSink
// ---------------------------------------------------------------------------

STDMETHODIMP FocusTextInputProcessor::OnCompositionTerminated(
    TfEditCookie, ITfComposition* pComposition) {
  // Our FinishComposition already detached its composition before EndComposition.
  if (pComposition == nullptr || pComposition != composition_) return S_OK;
  // 编辑控件主动终止组合（例如应用自己改了文本）。
  if (pComposition != nullptr && pComposition == composition_) {
    composition_->Release();
    composition_ = nullptr;
  }
  state_.store(CompositionState::kIdle, std::memory_order_relaxed);
  candidate_model_.Clear();
  candidate_window_.Show(false);
  // 组合是宿主终止的：此前发出的编辑请求必须作废，否则会往已结束的
  // 组合里补写文本。
  BumpGeneration();
  if (session_ != nullptr) {
    session_->CancelComposition();
  }
  ProbeLog("composition-terminated-by-host", 0);
  return S_OK;
}

}  // namespace focus
