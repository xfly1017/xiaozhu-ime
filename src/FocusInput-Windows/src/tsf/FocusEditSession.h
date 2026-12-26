// tsf/FocusEditSession.h — 编辑会话（获取 TfEditCookie 的唯一合法途径）
//
// TSF 的关键约束（已对照 Windows SDK 10.0.26100.0\um\msctf.h 核实）：
//   ITfContext **没有** RequestEditCookie 方法。获取 TfEditCookie 必须实现
//   ITfEditSession，并通过 ITfContext::RequestEditSession(tid, pes, flags,
//   &hrSession) 注册。TSF 随后回调 ITfEditSession::DoEditSession(ec)。
//
// 所有权模型（本文件的核心，2026-11-10 第一阶段改造）
// ------------------------------------------------
//   · Session 对象由本文件管理，**数据全部由任务自持**：任务对象里不允许出现
//     指向调用方栈帧的指针/引用。异步执行时栈帧早已消失，这是唯一的硬约束。
//   · 调用方在 RequestEditSession 返回后立刻调用 Release() 交还本地引用。
//     TSF 若接受了请求（同步已执行 / 异步已排队）会自行持有引用并在结束后释放；
//     若拒绝（TF_E_SYNCHRONOUS、TF_E_DISCONNECTED、E_*），引用计数归零，
//     对象在此刻销毁 —— 这就是"请求从未获得执行机会"时的清理路径。
//   · 微软文档（ITfEditSession 备注）明确：上下文被销毁、或本 TIP 在获得锁之前
//     被 Deactivate 时，DoEditSession **不会被调用**，因此清理必须放在析构函数里，
//     而不是 DoEditSession 里。本类的析构函数不执行任何文档操作，只释放内存。
//   · 「状态版本」：请求发出时记下组合态版本号，执行时比对；不一致即放弃写入。
//     这解决"异步请求迟到、写进已结束的组合"这一类错误，而不是悬空引用。
//
// 本阶段仍**只发同步请求**（EditSessionMode::kSync），行为与改造前一致；
// 异步能力先建好并用单元测试固定，降级策略留到下一阶段单独评估。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_TSF_FOCUS_EDIT_SESSION_H_
#define FOCUS_TSF_FOCUS_EDIT_SESSION_H_

#ifdef WIN32_LEAN_AND_MEAN
#undef WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <msctf.h>

#include <atomic>
#include <cstdint>
#include <memory>

namespace focus {

// 极简 COM 引用持有器（不引入 WRL）。
//
// 为什么自己写：任务对象可能在异步回调里执行，必须显式 AddRef/Release，
// 而裸指针一旦漏放就是宿主进程崩溃。本类只做引用计数，不做 QueryInterface。
template <typename T>
class ComRef {
 public:
  ComRef() = default;
  explicit ComRef(T* pointer) : pointer_(pointer) {
    if (pointer_ != nullptr) pointer_->AddRef();
  }
  ~ComRef() { reset(); }

  ComRef(const ComRef& other) : pointer_(other.pointer_) {
    if (pointer_ != nullptr) pointer_->AddRef();
  }
  ComRef& operator=(const ComRef& other) {
    if (this != &other) {
      reset();
      pointer_ = other.pointer_;
      if (pointer_ != nullptr) pointer_->AddRef();
    }
    return *this;
  }
  ComRef(ComRef&& other) noexcept : pointer_(other.pointer_) {
    other.pointer_ = nullptr;
  }
  ComRef& operator=(ComRef&& other) noexcept {
    if (this != &other) {
      reset();
      pointer_ = other.pointer_;
      other.pointer_ = nullptr;
    }
    return *this;
  }

  void reset() {
    if (pointer_ != nullptr) {
      pointer_->Release();
      pointer_ = nullptr;
    }
  }
  void reset(T* pointer) {
    reset();
    pointer_ = pointer;
    if (pointer_ != nullptr) pointer_->AddRef();
  }
  // 接管一份**已经持有**的引用，不再 AddRef。
  T* release() {
    T* pointer = pointer_;
    pointer_ = nullptr;
    return pointer;
  }
  T* get() const { return pointer_; }
  T* operator->() const { return pointer_; }
  explicit operator bool() const { return pointer_ != nullptr; }

 private:
  T* pointer_ = nullptr;
};

// 一次编辑请求的可观测结果。异步请求时调用方可能已经离开作用域，
// 因此统一用 shared_ptr<EditSessionResult> 传递，绝不传栈上地址。
struct EditSessionResult {
  // RequestEditSession 的返回值。S_OK 仅表示"请求被受理"。
  HRESULT request = E_PENDING;
  // phrSession。同步＝DoEditSession 的返回值；异步＝TF_S_ASYNC；
  // 同步被拒＝TF_E_SYNCHRONOUS；文档只读＝TS_E_READONLY。
  HRESULT session = E_PENDING;
  // Execute() 自身的返回值（未执行为 E_PENDING）。
  HRESULT apply = E_PENDING;
  bool requested = false;  // 是否真正发出过请求
  bool executed = false;   // DoEditSession 是否执行了任务
  bool abandoned = false;  // 因版本过期被主动放弃（不是失败）
  // 是否有任何"没白做"的迹象：执行过，或已排队待执行。
  bool accepted() const {
    return requested && (executed || session == TF_S_ASYNC);
  }
};

// 组合态版本号。处理器在每次组合状态跃迁（建立/提交/取消/重置/失焦）时 Bump()。
// 请求发出时记下当前值；执行时若已变化，说明这次写入已过期。
//
// 用 shared_ptr 而非裸指针持有：会话可能比处理器活得久（TSF 排队中），
// weak_ptr 失效即表示处理器已销毁，此时必须放弃而不是读已释放内存。
class EditSessionGeneration {
 public:
  uint64_t current() const { return value_.load(std::memory_order_acquire); }
  uint64_t Bump() {
    return value_.fetch_add(1, std::memory_order_acq_rel) + 1;
  }

 private:
  std::atomic<uint64_t> value_{0};
};

// 版本守卫。任务持有它，实现"状态版本 + 取消条件"。
class EditSessionGuard {
 public:
  EditSessionGuard() = default;
  EditSessionGuard(std::shared_ptr<EditSessionGeneration> generation,
                   uint64_t expected)
      : generation_(std::move(generation)), expected_(expected) {}

  // 仍然有效：处理器还活着，且组合态版本没变。
  bool alive() const {
    const auto generation = generation_.lock();
    return generation != nullptr && generation->current() == expected_;
  }

 private:
  std::weak_ptr<EditSessionGeneration> generation_;
  uint64_t expected_ = 0;
};

// 编辑任务：在 DoEditSession 内执行的实际工作。
//
// ⚠️ 实现必须自持全部数据（std::wstring 按值、COM 指针按引用计数），
//    禁止捕获调用方栈变量的引用/指针。单元测试
//    tests/test_edit_session.cpp 用"调用方数据先析构、再执行任务"的方式固定这条。
class EditSessionTask {
 public:
  virtual ~EditSessionTask() = default;
  // ec 只在本次调用期间有效，不得保存。
  virtual HRESULT Execute(TfEditCookie ec) = 0;
  // 执行前的最后一道判断：返回 false 表示这次请求已过期，直接放弃、不写文档。
  virtual bool StillWanted() { return true; }
};

// 带版本守卫的任务基类。
class VersionedEditSessionTask : public EditSessionTask {
 public:
  explicit VersionedEditSessionTask(EditSessionGuard guard)
      : guard_(std::move(guard)) {}
  bool StillWanted() override { return guard_.alive(); }

 private:
  EditSessionGuard guard_;
};

// 请求宿：把 ITfContext::RequestEditSession 收成可注入的单一入口。
// 生产走 ContextEditRequestHost；单元测试注入假宿主即可覆盖
// "同步成功/同步被拒/请求失败/异步受理/异步永不执行" 五种路径。
class EditRequestHost {
 public:
  virtual ~EditRequestHost() = default;
  virtual HRESULT Request(TfClientId client_id, ITfEditSession* session,
                          DWORD flags, HRESULT* session_result) = 0;
};

// ITfContext 的薄适配器：自持一次引用，保证请求期间 context 有效。
class ContextEditRequestHost final : public EditRequestHost {
 public:
  explicit ContextEditRequestHost(ITfContext* context);
  ~ContextEditRequestHost() override;

  ContextEditRequestHost(const ContextEditRequestHost&) = delete;
  ContextEditRequestHost& operator=(const ContextEditRequestHost&) = delete;

  HRESULT Request(TfClientId client_id, ITfEditSession* session, DWORD flags,
                  HRESULT* session_result) override;

  ITfContext* context() const { return context_; }
  bool alive() const { return context_ != nullptr; }

 private:
  ITfContext* context_ = nullptr;
};

// 请求模式。本阶段生产代码只用 kSync。
enum class EditSessionMode : int {
  kSync = 0,      // TF_ES_SYNC：必须同步，否则失败（不排队）
  kDontCare = 1,  // TF_ES_ASYNCDONTCARE：TSF 自选，优先同步（下一阶段降级用）
  kAsync = 2,     // TF_ES_ASYNC：必须异步（本阶段不使用）
};

// 访问权限。
enum class EditSessionAccess : int {
  kRead = 0,   // TF_ES_READ
  kReadWrite = 1,
};

// 发一次编辑请求。
//
// 返回值语义：true 表示"请求已被受理"——同步模式下任务已执行且未报错，
// 或异步模式下已排队。调用方**不要**用返回值判断"文档是否被改"，
// 应读 result->executed / apply。
bool RunEditSessionOn(TfClientId client_id, EditRequestHost& host,
                      std::unique_ptr<EditSessionTask> task,
                      const std::shared_ptr<EditSessionResult>& result,
                      EditSessionMode mode = EditSessionMode::kSync,
                      EditSessionAccess access = EditSessionAccess::kReadWrite);

// 便捷重载：直接给 ITfContext（内部临时构造 ContextEditRequestHost）。
bool RunEditSession(TfClientId client_id, ITfContext* context,
                    std::unique_ptr<EditSessionTask> task,
                    const std::shared_ptr<EditSessionResult>& result,
                    EditSessionMode mode = EditSessionMode::kSync,
                    EditSessionAccess access = EditSessionAccess::kReadWrite);

}  // namespace focus

#endif  // FOCUS_TSF_FOCUS_EDIT_SESSION_H_
