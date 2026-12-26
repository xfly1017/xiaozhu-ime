// tsf/FocusEditSession.cpp
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include "tsf/FocusEditSession.h"

#include <new>
#include <utility>

#include "common/Logger.h"

namespace focus {
namespace {
constexpr char kLogComp[] = "tsf-edit";

// 会话对象。只做转发与计数，不含业务逻辑。
//
// 引用计数约定（与文件头注释一致）：
//   1  —— 创建者持有；
//   +1 —— TSF 在受理请求后自行持有，DoEditSession 结束后释放；
//   创建者在 RequestEditSession 返回后立刻 Release 自己那一份。
class EditSessionImpl final : public ITfEditSession {
 public:
  EditSessionImpl(std::unique_ptr<EditSessionTask> task,
                  std::shared_ptr<EditSessionResult> result)
      : task_(std::move(task)), result_(std::move(result)) {}

  EditSessionImpl(const EditSessionImpl&) = delete;
  EditSessionImpl& operator=(const EditSessionImpl&) = delete;

  // ---- IUnknown ----
  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
    if (ppv == nullptr) return E_POINTER;
    *ppv = nullptr;
    if (riid == IID_IUnknown || riid == IID_ITfEditSession) {
      *ppv = static_cast<ITfEditSession*>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }

  STDMETHODIMP_(ULONG) AddRef() override {
    return static_cast<ULONG>(::InterlockedIncrement(&ref_));
  }

  STDMETHODIMP_(ULONG) Release() override {
    const LONG remaining = ::InterlockedDecrement(&ref_);
    if (remaining == 0) delete this;
    return static_cast<ULONG>(remaining);
  }

  // ---- ITfEditSession ----
  STDMETHODIMP DoEditSession(TfEditCookie ec) override {
    if (task_ == nullptr) return E_UNEXPECTED;
    if (!task_->StillWanted()) {
      // 过期请求：不写文档，但也不算错误。清掉任务，避免数据滞留到析构。
      task_.reset();
      if (result_ != nullptr) {
        result_->executed = false;
        result_->abandoned = true;
        result_->apply = S_FALSE;
      }
      return S_OK;
    }
    const HRESULT hr = task_->Execute(ec);
    // 任务执行完立刻释放其持有的数据（可能含 context 引用与大字符串）。
    task_.reset();
    if (result_ != nullptr) {
      result_->executed = true;
      result_->apply = hr;
    }
    return hr;
  }

 private:
  // 注意：本 SDK 的 IUnknown 没有虚析构，所以不能标 override；
  // 我们只在 Release() 里以静态类型 delete this，不通过接口指针 delete。
  ~EditSessionImpl() = default;

  LONG ref_ = 1;
  std::unique_ptr<EditSessionTask> task_;
  std::shared_ptr<EditSessionResult> result_;
};

DWORD BuildFlags(EditSessionMode mode, EditSessionAccess access) {
  DWORD flags = access == EditSessionAccess::kReadWrite ? TF_ES_READWRITE
                                                        : TF_ES_READ;
  switch (mode) {
    case EditSessionMode::kSync:
      flags |= TF_ES_SYNC;
      break;
    case EditSessionMode::kDontCare:
      // ⚠️ 不是 TF_ES_ASYNC。官方定义：由 TSF 决定同步或异步，"会优先安排
      //    同步以获得更好性能"，因此不会因为无法同步而失败。
      flags |= TF_ES_ASYNCDONTCARE;
      break;
    case EditSessionMode::kAsync:
      flags |= TF_ES_ASYNC;
      break;
  }
  return flags;
}

}  // namespace

ContextEditRequestHost::ContextEditRequestHost(ITfContext* context)
    : context_(context) {
  if (context_ != nullptr) context_->AddRef();
}

ContextEditRequestHost::~ContextEditRequestHost() {
  if (context_ != nullptr) {
    context_->Release();
    context_ = nullptr;
  }
}

HRESULT ContextEditRequestHost::Request(TfClientId client_id,
                                        ITfEditSession* session, DWORD flags,
                                        HRESULT* session_result) {
  if (context_ == nullptr) {
    if (session_result != nullptr) *session_result = E_FAIL;
    return E_UNEXPECTED;
  }
  return context_->RequestEditSession(client_id, session, flags,
                                      session_result);
}

bool RunEditSessionOn(TfClientId client_id, EditRequestHost& host,
                      std::unique_ptr<EditSessionTask> task,
                      const std::shared_ptr<EditSessionResult>& result,
                      EditSessionMode mode, EditSessionAccess access) {
  if (task == nullptr) return false;
  if (result != nullptr) *result = EditSessionResult();

  EditSessionImpl* impl =
      new (std::nothrow) EditSessionImpl(std::move(task), result);
  if (impl == nullptr) {
    FOCUS_LOG_ERROR(kLogComp, "分配编辑会话失败");
    if (result != nullptr) {
      result->requested = false;
      result->request = E_OUTOFMEMORY;
      result->session = E_OUTOFMEMORY;
    }
    return false;
  }

  HRESULT session_result = E_FAIL;
  const DWORD flags = BuildFlags(mode, access);
  const HRESULT hr = host.Request(client_id, impl, flags, &session_result);

  if (result != nullptr) {
    result->requested = true;
    result->request = hr;
    result->session = session_result;
  }

  // 交还本地引用：
  //   同步已执行 → TSF 已释放其引用，此处归零并销毁；
  //   异步已受理 → TSF 持有引用，对象存活到 DoEditSession 之后；
  //   请求被拒   → 无人持有，此处归零并销毁（"从未获得执行机会"的清理路径）。
  impl->Release();

  if (FAILED(hr)) {
    FOCUS_LOG_ERROR(kLogComp, "RequestEditSession 失败 hr=0x%08X",
                    static_cast<unsigned>(hr));
    return false;
  }
  if (FAILED(session_result)) {
    // 典型值：TF_E_SYNCHRONOUS（同步不可用）、TF_E_DISCONNECTED（context 已失效）、
    //         TS_E_READONLY（文档只读）。
    FOCUS_LOG_WARN(kLogComp, "编辑会话被拒 hrSession=0x%08X",
                   static_cast<unsigned>(session_result));
    return false;
  }
  // session_result == TF_S_ASYNC 属正常（异步已排队），不算失败。
  return true;
}

bool RunEditSession(TfClientId client_id, ITfContext* context,
                    std::unique_ptr<EditSessionTask> task,
                    const std::shared_ptr<EditSessionResult>& result,
                    EditSessionMode mode, EditSessionAccess access) {
  if (context == nullptr) {
    if (result != nullptr) {
      result->requested = false;
      result->session = E_INVALIDARG;
    }
    return false;
  }
  ContextEditRequestHost host(context);
  return RunEditSessionOn(client_id, host, std::move(task), result, mode,
                          access);
}

}  // namespace focus
