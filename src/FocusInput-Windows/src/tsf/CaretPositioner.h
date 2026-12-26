// tsf/CaretPositioner.h — 候选窗锚点解析（探测 → 分类 → 决策 → 回退）
//
// 为什么单独成库：这段逻辑原本整个塞在 FocusTextInputProcessor::PositionCandidateWindow
// 里，只能通过"装到真实宿主里打字"来验证。抽出来之后：
//   · 逻辑与 TSF 生命周期解耦，可用假 ITfContext / ITfContextView 完整驱动（L1 测试）；
//   · 失败原因可以结构化输出，不需要靠猜"到底是没布局还是压根没视图"。
//
// 行为契约（与阶段一完全一致，本文件不改变定位语义）：
//   1. 先问 ITfContextView::GetTextExt（编辑器自己报告的插入符矩形）；
//   2. 拿不到时退回 GUITHREADINFO.hwndCaret（传统 Win32 编辑控件）；
//   3. 再拿不到时退回鼠标位置 —— 但**只在候选窗尚未显示时**，窗口已显示就保持原位；
//   4. context 已断开（不在文档栈上）时一律收起，不留残窗。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_TSF_CARET_POSITIONER_H_
#define FOCUS_TSF_CARET_POSITIONER_H_

#ifdef WIN32_LEAN_AND_MEAN
#undef WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <msctf.h>

#include "tsf/CaretAnchor.h"

namespace focus {

// 失败原因码。
//
// 一条记录只落一个原因：**不要把不同原因合并**，否则日志里"都是 failed"，
// 又回到只能靠猜的状态。判断顺序即优先级（先 HRESULT，再视图，再矩形）。
enum class CaretFailureReason : int {
  kNone = 0,          // 拿到锚点（ok / clipped-accepted）
  kNoContext,         // 进来时 context 就是空的
  kSessionRejected,   // 同步编辑会话被拒 / 未被受理，探测代码根本没跑
  kNoView,            // GetActiveView 失败或返回空
  kNoSelection,       // 既取不到选区，也没有组合范围
  kNoLayout,          // TS_E_NOLAYOUT：布局还没算出来（正常的临时状态）
  kTextExtFailed,     // GetTextExt 其它失败（含 TF_E_NOLOCK）
  kEmptyRect,         // S_OK 但矩形不可用（全是 0 / 倒置 / 零高）
  kClippedRejected,   // 拿到 clipped 矩形，但策略不接受
  kDisconnected,      // context 已不在文档栈上
};

const char* CaretFailureReasonName(CaretFailureReason reason);

// 原因 → 日志标签（"caret-notext" 等固定字面量）。
// 与 Name 分开的理由：Name 是人读的短名，Tag 是日志的 stage 字段，
// 统计脚本按它分组，必须是稳定的常量。单元测试同时固定这两者的取值。
const char* CaretDiagnosticTag(CaretFailureReason reason);

// 策略。生产默认值 = 阶段一已确定的行为，L1 测试用它验证"拒绝 clipped"这条分支。
struct CaretPolicy {
  // 是否接受 pfClipped = TRUE 的矩形。生产为 true：矩形仍标定文本在屏幕上的
  // 位置，贴住可见部分优于贴住鼠标。
  bool accept_clipped = true;
};

// 一次定位的完整诊断。
struct CaretDiagnostics {
  CaretProbeStatus status = CaretProbeStatus::kFailed;
  CaretDecision decision = CaretDecision::kHide;
  CaretProbeSource source = CaretProbeSource::kNone;
  CaretFailureReason reason = CaretFailureReason::kNone;

  // decision == kPlace 时应当应用的矩形（屏幕坐标）。
  RECT rect = {};
  bool rect_usable = false;
  bool window_visible = false;

  // 原始 HRESULT，用于区分"同一原因码下的不同成因"。
  HRESULT request_hr = S_OK;    // RequestEditSession 的返回值
  // *phrSession（TSF 回填的会话受理结果）。
  //
  // 为什么必须单列：会话被拒时 RequestEditSession 本身返回 S_OK，拒绝码
  // （TF_E_SYNCHRONOUS / TF_E_DISCONNECTED / TS_E_READONLY）只出现在
  // *phrSession 里。只记 request_hr 会让"会话被拒"永远显示 0x00000000，
  // 等于把最需要的那条线索丢掉。
  HRESULT session_hr = S_OK;
  HRESULT apply_hr = S_OK;      // DoEditSession 的返回值（会话体自身）
  HRESULT view_hr = S_OK;       // GetActiveView
  HRESULT selection_hr = S_OK;  // GetSelection
  HRESULT ext_hr = S_OK;        // 最后一次 GetTextExt

  bool accepted() const { return reason == CaretFailureReason::kNone; }
};

// 定位结果的累计计数（L2 真实使用统计）。
//
// 为什么需要累计：失败会逐条写日志，成功却因为热路径成本被 ProbeLog 抑制，
// 只数失败行无法算"成功率"（分母缺失），只能得到"失败 165 次"这种没有
// 参照的绝对数。这里在内存里累加，每 30 秒落一行，成功率这才算得出来。
struct CaretTally {
  unsigned attempts = 0;           // 定位尝试总数（= 分母）
  unsigned ok = 0;                 // 拿到非 clipped 矩形
  unsigned clipped = 0;            // 拿到 clipped 矩形并采用
  unsigned clipped_rejected = 0;   // 拿到 clipped 但策略拒绝（生产不会出现）
  unsigned no_context = 0;
  unsigned session_rejected = 0;
  unsigned no_view = 0;
  unsigned no_selection = 0;
  unsigned no_layout = 0;
  unsigned notext = 0;
  unsigned empty_rect = 0;
  unsigned disconnected = 0;
  unsigned placed = 0;             // 决策：按锚点放置
  unsigned kept = 0;               // 决策：已显示 + 无锚点 → 保持原位
  unsigned hidden = 0;             // 决策：context 失效 → 收起
  unsigned show_failed = 0;        // 首次显示且最终落到鼠标（用户可见的兜底）
  unsigned hwnd_fallback = 0;      // 实际采用 hwndCaret
  unsigned cursor_fallback = 0;    // 实际采用鼠标
};

// 把一次诊断并入计数。纯函数（不改 d），可单测。
inline void AccumulateCaretTally(CaretTally* tally, const CaretDiagnostics& d) {
  if (tally == nullptr) return;
  CaretTally& t = *tally;
  ++t.attempts;
  switch (d.reason) {
    case CaretFailureReason::kNone:
      if (d.status == CaretProbeStatus::kClipped) ++t.clipped;
      else ++t.ok;
      break;
    case CaretFailureReason::kNoContext: ++t.no_context; break;
    case CaretFailureReason::kSessionRejected: ++t.session_rejected; break;
    case CaretFailureReason::kNoView: ++t.no_view; break;
    case CaretFailureReason::kNoSelection: ++t.no_selection; break;
    case CaretFailureReason::kNoLayout: ++t.no_layout; break;
    case CaretFailureReason::kTextExtFailed: ++t.notext; break;
    case CaretFailureReason::kEmptyRect: ++t.empty_rect; break;
    case CaretFailureReason::kClippedRejected: ++t.clipped_rejected; break;
    case CaretFailureReason::kDisconnected: ++t.disconnected; break;
  }
  switch (d.decision) {
    case CaretDecision::kPlace: ++t.placed; break;
    case CaretDecision::kKeepCurrent: ++t.kept; break;
    case CaretDecision::kHide: ++t.hidden; break;
    case CaretDecision::kTryFallback: break;  // 中间态，不落最终决策
  }
  if (d.source == CaretProbeSource::kHwndCaret) ++t.hwnd_fallback;
  if (d.source == CaretProbeSource::kCursorFallback) ++t.cursor_fallback;
  // "首次显示就落到鼠标"才是用户能看见的兜底；窗口已显示时不会移动。
  if (!d.window_visible && d.source == CaretProbeSource::kCursorFallback) {
    ++t.show_failed;
  }
}

// 回退探针。抽成接口是为了让 L1 测试能确定性地制造
// "没有 hwnd 插入符 / 有 hwnd 插入符 / 鼠标在屏幕外" 三种情形，
// 而不是依赖测试机当时的真实焦点与鼠标位置。
class CaretFallbackProbe {
 public:
  virtual ~CaretFallbackProbe() = default;
  // 前台宿主线程的插入符（客户区坐标 → 屏幕坐标）。返回 false 表示取不到。
  virtual bool HwndCaret(RECT* out) = 0;
  // 鼠标位置换算成的一个"1 像素高"的矩形。
  virtual bool CursorCell(RECT* out) = 0;
};

// 生产实现：GetGUIThreadInfo + GetCursorPos。
CaretFallbackProbe& SystemCaretFallback();

// 解析一次锚点。
//
// 只读：不改文档、不碰窗口、不写日志。调用方拿到 CaretDiagnostics 后自行
// 决定"记什么日志、把窗口挪到哪"。
CaretDiagnostics ResolveCaretAnchor(ITfContext* context,
                                    ITfComposition* composition,
                                    TfClientId client_id,
                                    bool window_visible,
                                    const CaretPolicy& policy,
                                    CaretFallbackProbe* fallback);

}  // namespace focus

#endif  // FOCUS_TSF_CARET_POSITIONER_H_
