// tests/test_edit_session.cpp — 编辑会话所有权 / 版本守卫 / 生命周期
//
// 为什么这组测试能在没有 TSF 宿主的情况下证明问题：
//   ITfContext::RequestEditSession 的契约被抽成了 EditRequestHost。
//   假宿主可以精确复现五种真实路径：
//     1. 同步受理并立即回调 DoEditSession
//     2. 同步被拒（TF_E_SYNCHRONOUS）
//     3. RequestEditSession 本身失败（TF_E_DISCONNECTED / E_*）
//     4. 异步受理（TSF 持有引用，稍后回调）
//     5. 异步受理但永不回调（上下文销毁 / TIP 被 Deactivate）
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include "tests/test_framework.h"
#include "tsf/FocusEditSession.h"

#include <string>
#include <vector>

namespace {

// 存活任务计数：用来证明"请求没执行也必须释放数据"。
int g_live_tasks = 0;

// 记录任务看到的文本 —— 若任务持有了调用方栈引用，这里读到的就是垃圾。
struct SeenOutcome {
  std::wstring text;
  int executions = 0;
};

class TextTask final : public focus::EditSessionTask {
 public:
  TextTask(const std::wstring& text, std::shared_ptr<SeenOutcome> outcome)
      : text_(text),  // 按值拷贝：这是被测试的核心行为
        outcome_(std::move(outcome)) {
    ++g_live_tasks;
  }
  ~TextTask() override { --g_live_tasks; }

  HRESULT Execute(TfEditCookie) override {
    if (outcome_ != nullptr) {
      ++outcome_->executions;
      outcome_->text = text_;
    }
    return S_OK;
  }

 private:
  std::wstring text_;
  std::shared_ptr<SeenOutcome> outcome_;
};

// 带版本守卫的任务：版本变了就不执行。
class GuardedTask final : public focus::VersionedEditSessionTask {
 public:
  GuardedTask(focus::EditSessionGuard guard, std::shared_ptr<SeenOutcome> outcome)
      : VersionedEditSessionTask(std::move(guard)), outcome_(std::move(outcome)) {
    ++g_live_tasks;
  }
  ~GuardedTask() override { --g_live_tasks; }

  HRESULT Execute(TfEditCookie) override {
    if (outcome_ != nullptr) {
      ++outcome_->executions;
      outcome_->text = L"applied";
    }
    return S_OK;
  }

 private:
  std::shared_ptr<SeenOutcome> outcome_;
};

enum class HostMode {
  kSync,          // 同步受理并回调
  kRejectSync,    // phrSession = TF_E_SYNCHRONOUS
  kRequestFail,   // RequestEditSession 返回失败
  kAsyncRetain,   // 异步受理，TSF 持有一份引用
};

class FakeHost final : public focus::EditRequestHost {
 public:
  HostMode mode = HostMode::kSync;
  DWORD last_flags = 0;
  int requests = 0;
  std::vector<ITfEditSession*> pending;

  HRESULT Request(TfClientId, ITfEditSession* session, DWORD flags,
                  HRESULT* session_result) override {
    ++requests;
    last_flags = flags;
    switch (mode) {
      case HostMode::kSync: {
        const HRESULT hr = session->DoEditSession(0);
        if (session_result != nullptr) *session_result = hr;
        return S_OK;
      }
      case HostMode::kRejectSync:
        if (session_result != nullptr) *session_result = TF_E_SYNCHRONOUS;
        return S_OK;
      case HostMode::kRequestFail:
        if (session_result != nullptr) *session_result = E_FAIL;
        return TF_E_DISCONNECTED;
      case HostMode::kAsyncRetain:
        // 真实 TSF 会为排队的会话持有一份引用，否则调用方交还后对象就没了。
        session->AddRef();
        pending.push_back(session);
        if (session_result != nullptr) *session_result = TF_S_ASYNC;
        return S_OK;
    }
    return E_FAIL;
  }

  // 模拟"稍后真正执行"。
  void Drain() {
    const auto queued = pending;
    pending.clear();
    for (auto* session : queued) {
      session->DoEditSession(0);
      session->Release();
    }
  }

  // 模拟"上下文销毁 / TIP 被 Deactivate，回调永远不会来"。
  void DropPending() {
    const auto queued = pending;
    pending.clear();
    for (auto* session : queued) session->Release();
  }
};

// 最小的 COM 对象，用于验证 ComRef 的引用计数平衡。
class ComProbe : public IUnknown {
 public:
  STDMETHODIMP QueryInterface(REFIID, void** ppv) override {
    if (ppv == nullptr) return E_POINTER;
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  STDMETHODIMP_(ULONG) AddRef() override { return ++references; }
  STDMETHODIMP_(ULONG) Release() override {
    const ULONG remaining = --references;
    if (remaining == 0) ++destructions;
    return remaining;
  }
  ULONG references = 0;
  int destructions = 0;
};

}  // namespace

// ---------------------------------------------------------------------------
// 同步路径：行为必须与改造前一致
// ---------------------------------------------------------------------------

TEST(EditSession, SyncExecutesAndReportsSuccess) {
  FakeHost host;
  auto outcome = std::make_shared<SeenOutcome>();
  auto result = std::make_shared<focus::EditSessionResult>();

  const bool accepted = focus::RunEditSessionOn(
      1, host, std::make_unique<TextTask>(L"nihao", outcome), result,
      focus::EditSessionMode::kSync, focus::EditSessionAccess::kReadWrite);

  EXPECT_TRUE(accepted);
  EXPECT_EQ(outcome->executions, 1);
  EXPECT_EQ(outcome->text, std::wstring(L"nihao"));
  EXPECT_TRUE(result->requested);
  EXPECT_TRUE(result->executed);
  EXPECT_FALSE(result->abandoned);
  EXPECT_EQ(result->apply, S_OK);
  EXPECT_TRUE(result->accepted());
  EXPECT_EQ(g_live_tasks, 0);  // 任务已随会话析构
}

TEST(EditSession, SyncModeUsesReadWriteFlag) {
  FakeHost host;
  auto result = std::make_shared<focus::EditSessionResult>();
  focus::RunEditSessionOn(1, host,
                          std::make_unique<TextTask>(L"a", nullptr), result,
                          focus::EditSessionMode::kSync,
                          focus::EditSessionAccess::kReadWrite);
  EXPECT_TRUE((host.last_flags & TF_ES_SYNC) != 0);
  EXPECT_EQ(host.last_flags & static_cast<DWORD>(TF_ES_READWRITE),
            static_cast<DWORD>(TF_ES_READWRITE));
}

TEST(EditSession, ReadOnlyProbeUsesReadFlag) {
  FakeHost host;
  focus::RunEditSessionOn(1, host,
                          std::make_unique<TextTask>(L"a", nullptr), nullptr,
                          focus::EditSessionMode::kSync,
                          focus::EditSessionAccess::kRead);
  // ⚠️ SDK 里 TF_ES_READWRITE = 0x6 且**包含** TF_ES_READ(0x2)，
  //    所以只能用"掩码后等于哪个值"来判断，不能用 & 判非零。
  EXPECT_EQ(host.last_flags & static_cast<DWORD>(TF_ES_READWRITE),
            static_cast<DWORD>(TF_ES_READ));
}

// kDontCare 必须映射到 TF_ES_ASYNCDONTCARE，而不是 TF_ES_ASYNC。
// 依据：官方文档说 ASYNCDONTCARE 由 TSF 决定同步/异步且优先同步，
// 因此不会因为"无法同步"而失败；ASYNC 则强制异步。
TEST(EditSession, DontCareModeDoesNotForceAsyncFlag) {
  FakeHost host;
  focus::RunEditSessionOn(1, host,
                          std::make_unique<TextTask>(L"a", nullptr), nullptr,
                          focus::EditSessionMode::kDontCare,
                          focus::EditSessionAccess::kReadWrite);
  // ⚠️ TF_ES_ASYNCDONTCARE 的值就是 0（msctf.h:3362），
  //    无法用"位被置上"来验证。能验证的是：既不强制同步、也不强制异步。
  EXPECT_EQ(static_cast<DWORD>(TF_ES_ASYNCDONTCARE), 0u);
  EXPECT_TRUE((host.last_flags & TF_ES_SYNC) == 0);
  EXPECT_TRUE((host.last_flags & TF_ES_ASYNC) == 0);
  EXPECT_EQ(host.last_flags & static_cast<DWORD>(TF_ES_READWRITE),
            static_cast<DWORD>(TF_ES_READWRITE));
}

// ---------------------------------------------------------------------------
// 失败路径：请求没被执行，数据必须被释放
// ---------------------------------------------------------------------------

TEST(EditSession, SyncRejectedReleasesTaskWithoutExecuting) {
  FakeHost host;
  host.mode = HostMode::kRejectSync;
  auto outcome = std::make_shared<SeenOutcome>();
  auto result = std::make_shared<focus::EditSessionResult>();

  const bool accepted = focus::RunEditSessionOn(
      1, host, std::make_unique<TextTask>(L"nihao", outcome), result);

  EXPECT_FALSE(accepted);
  EXPECT_EQ(outcome->executions, 0);
  EXPECT_EQ(result->session, TF_E_SYNCHRONOUS);
  EXPECT_FALSE(result->executed);
  EXPECT_FALSE(result->accepted());
  EXPECT_EQ(g_live_tasks, 0);  // 被拒也不能泄漏任务
}

TEST(EditSession, RequestFailureReleasesTask) {
  FakeHost host;
  host.mode = HostMode::kRequestFail;
  auto result = std::make_shared<focus::EditSessionResult>();

  const bool accepted = focus::RunEditSessionOn(
      1, host, std::make_unique<TextTask>(L"x", nullptr), result);

  EXPECT_FALSE(accepted);
  EXPECT_EQ(result->request, TF_E_DISCONNECTED);
  EXPECT_TRUE(result->requested);  // 请求确实发出过
  EXPECT_EQ(g_live_tasks, 0);
}

TEST(EditSession, NullContextIsRejectedWithoutLeak) {
  auto result = std::make_shared<focus::EditSessionResult>();
  const bool accepted =
      focus::RunEditSession(1, nullptr,
                            std::make_unique<TextTask>(L"x", nullptr), result);
  EXPECT_FALSE(accepted);
  EXPECT_EQ(result->session, E_INVALIDARG);
  EXPECT_EQ(g_live_tasks, 0);
}

// ---------------------------------------------------------------------------
// 异步路径：调用方栈已消失，任务仍必须看到正确的数据
// ---------------------------------------------------------------------------

TEST(EditSession, AsyncPayloadSurvivesCallerScope) {
  FakeHost host;
  host.mode = HostMode::kAsyncRetain;
  auto outcome = std::make_shared<SeenOutcome>();
  auto result = std::make_shared<focus::EditSessionResult>();

  {
    // 刻意用局部变量模拟真实调用点：请求返回后立刻离开作用域。
    std::wstring local = L"zhongguo";
    const bool accepted = focus::RunEditSessionOn(
        1, host, std::make_unique<TextTask>(local, outcome), result);
    EXPECT_TRUE(accepted);
    EXPECT_EQ(result->session, TF_S_ASYNC);
    EXPECT_FALSE(result->executed);   // 尚未执行
    EXPECT_TRUE(result->accepted());  // 但已排队，不算失败
  }
  // 调用方数据已经销毁；此时才回调 DoEditSession。
  host.Drain();

  EXPECT_EQ(outcome->executions, 1);
  EXPECT_EQ(outcome->text, std::wstring(L"zhongguo"));  // 不是悬空引用
  EXPECT_EQ(g_live_tasks, 0);
}

TEST(EditSession, AsyncNeverExecutedStillReleasesTask) {
  FakeHost host;
  host.mode = HostMode::kAsyncRetain;
  auto outcome = std::make_shared<SeenOutcome>();

  focus::RunEditSessionOn(1, host,
                          std::make_unique<TextTask>(L"abc", outcome), nullptr);
  EXPECT_EQ(g_live_tasks, 1);  // 排队中，任务还活着

  // 上下文销毁 / TIP 被 Deactivate：文档明确 DoEditSession 不会被调用。
  host.DropPending();

  EXPECT_EQ(outcome->executions, 0);
  EXPECT_EQ(g_live_tasks, 0);  // 清理必须发生在析构，而不是 DoEditSession
}

// ---------------------------------------------------------------------------
// 状态版本：迟到的请求不得写入已结束的组合
// ---------------------------------------------------------------------------

TEST(EditSession, StaleGuardSkipsExecution) {
  auto generation = std::make_shared<focus::EditSessionGeneration>();
  auto guard = focus::EditSessionGuard(generation, generation->current());
  auto outcome = std::make_shared<SeenOutcome>();
  auto result = std::make_shared<focus::EditSessionResult>();

  FakeHost host;
  host.mode = HostMode::kAsyncRetain;
  focus::RunEditSessionOn(1, host,
                          std::make_unique<GuardedTask>(guard, outcome), result);

  // 组合在请求排队期间结束（提交/取消/失焦都会推进版本号）。
  generation->Bump();
  host.Drain();

  EXPECT_EQ(outcome->executions, 0);  // 没有写入文档
  EXPECT_TRUE(result->abandoned);
  EXPECT_FALSE(result->executed);
  EXPECT_EQ(result->apply, S_FALSE);
  EXPECT_EQ(g_live_tasks, 0);
}

TEST(EditSession, FreshGuardExecutes) {
  auto generation = std::make_shared<focus::EditSessionGeneration>();
  auto guard = focus::EditSessionGuard(generation, generation->current());
  auto outcome = std::make_shared<SeenOutcome>();

  FakeHost host;
  host.mode = HostMode::kAsyncRetain;
  focus::RunEditSessionOn(1, host,
                          std::make_unique<GuardedTask>(guard, outcome), nullptr);
  host.Drain();

  EXPECT_EQ(outcome->executions, 1);
  EXPECT_EQ(outcome->text, std::wstring(L"applied"));
}

// 处理器销毁后，守卫必须自动失效（weak_ptr 过期），而不是读已释放内存。
TEST(EditSession, GuardExpiresWithGenerationOwner) {
  auto generation = std::make_shared<focus::EditSessionGeneration>();
  auto guard = focus::EditSessionGuard(generation, generation->current());
  EXPECT_TRUE(guard.alive());
  generation.reset();
  EXPECT_FALSE(guard.alive());
}

TEST(EditSession, BumpMakesPreviousVersionStale) {
  focus::EditSessionGeneration generation;
  const uint64_t before = generation.current();
  const uint64_t after = generation.Bump();
  EXPECT_NE(before, after);
  EXPECT_EQ(generation.current(), after);
}

// 处理器销毁（= TIP 被 Deactivate 后释放）时，仍在排队的请求必须自动失效。
// 官方文档：上下文销毁或 TIP 在拿到锁之前被 Deactivate，DoEditSession 不会被调用；
// 我们的版本守卫在此之上再保证"即使被调用也不写文档"。
TEST(EditSession, QueuedRequestDiesWithProcessor) {
  auto generation = std::make_shared<focus::EditSessionGeneration>();
  auto guard = focus::EditSessionGuard(generation, generation->current());
  auto outcome = std::make_shared<SeenOutcome>();

  FakeHost host;
  host.mode = HostMode::kAsyncRetain;
  focus::RunEditSessionOn(1, host,
                          std::make_unique<GuardedTask>(guard, outcome), nullptr);

  generation.reset();  // 处理器销毁，守卫的 weak_ptr 过期
  host.Drain();        // TSF 仍然把排队的会话回调了一次

  EXPECT_EQ(outcome->executions, 0);
  EXPECT_EQ(g_live_tasks, 0);
}

// ---------------------------------------------------------------------------
// COM 引用计数
// ---------------------------------------------------------------------------

TEST(EditSession, ComRefBalancesReferences) {
  ComProbe* probe = new ComProbe();
  probe->AddRef();  // 调用方自己那份
  {
    focus::ComRef<IUnknown> ref(probe);
    EXPECT_EQ(probe->references, 2u);
    {
      focus::ComRef<IUnknown> copy(ref);
      EXPECT_EQ(probe->references, 3u);
    }
    EXPECT_EQ(probe->references, 2u);
    focus::ComRef<IUnknown> moved(std::move(ref));
    EXPECT_EQ(probe->references, 2u);
    EXPECT_TRUE(!ref);  // 被移动后为空
  }
  EXPECT_EQ(probe->references, 1u);
  probe->Release();
  EXPECT_EQ(probe->destructions, 1);
}

TEST(EditSession, ComRefReleaseTransfersOwnership) {
  ComProbe* probe = new ComProbe();
  probe->AddRef();
  {
    focus::ComRef<IUnknown> ref(probe);
    IUnknown* taken = ref.release();
    EXPECT_TRUE(!ref);
    EXPECT_EQ(probe->references, 2u);  // 没有被释放
    taken->Release();
    taken->Release();
  }
  EXPECT_EQ(probe->destructions, 1);
}
