// ui/CandidateWindow.h — 候选词窗口（原生 Win32，任务书 G3-A2）
//
// 设计约束
// --------
// · 只消费 CandidateListViewModel，**不依赖 TSF，也不依赖 librime 类型**。
//   未来 TSF 接入时只需在宿主层把引擎状态喂给 ViewModel。
// · 窗口**不抢焦点**：WS_EX_NOACTIVATE + SW_SHOWNOACTIVATE +
//   点击时用 WM_NCHITTEST 判定命中区域后临时激活自己处理选择，
//   选完立刻把焦点还给宿主。
// · 不显示动画（G3-A2 要求：稳定清晰优先）。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_UI_CANDIDATE_WINDOW_H_
#define FOCUS_UI_CANDIDATE_WINDOW_H_

#include <windows.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ui/CandidateListViewModel.h"
#include "ui/CandidatePlacement.h"

namespace focus {

// 视觉规格。后续与 Android「专注输入法」统一品牌时只改这里。
//
// 布局：固定宽度，默认单行；展开时最多显示五行，按实际宽度分行。
// 旧版是竖排 7 行，240×200dip 会遮住 7 行正文 —— 这是「丑」的主因。
struct UiTheme {
  int font_size_pt = 15;
  int padding_dip = 4;            // 窗口内边距
  int item_padding_dip = 6;       // 候选左右内边距
  int item_spacing_dip = 8;       // 候选之间
  int corner_radius_dip = 20;
  int min_width_dip = 0;          // 横排自适应，无需最小宽度
  int max_width_dip = 570;
  int line_spacing_dip = 12;

  COLORREF background = RGB(255, 255, 255);
  COLORREF border = RGB(226, 229, 233);
  COLORREF text = RGB(32, 39, 50);
  COLORREF text_highlight = RGB(255, 255, 255);
  COLORREF text_selected = RGB(255, 255, 255);
  COLORREF highlight_background = RGB(97, 184, 97);
  COLORREF page_indicator = RGB(154, 160, 166);
  COLORREF composition = RGB(255, 255, 255);
};

// 窗口位置策略。

// 候选窗回调（宿主实现）。
class ICandidateWindowSink {
 public:
  virtual ~ICandidateWindowSink() = default;
  // 用户选中某条候选（页内位置，0-based）。窗口随后应隐藏。
  virtual void OnCandidatePicked(uint32_t page_index) = 0;
  // 用户请求翻页。
  virtual void OnPageRequested(bool next) = 0;
  virtual void OnSettingsRequested() {}
};

class CandidateWindow {
 public:
  CandidateWindow();
  ~CandidateWindow();

  CandidateWindow(const CandidateWindow&) = delete;
  CandidateWindow& operator=(const CandidateWindow&) = delete;

  // ---- 生命周期 ----

  bool Create(HINSTANCE instance, HWND owner);
  void Destroy();
  HWND handle() const { return hwnd_; }
  bool alive() const { return hwnd_ != nullptr && ::IsWindow(hwnd_); }

  void SetSink(ICandidateWindowSink* sink) { sink_ = sink; }

  // ---- 内容 ----
  //
  // ⚠️ 传**指针**而非拷贝：候选窗的高亮位置由用户操作改变，
  //    宿主需要读到同一个状态（例如「按回车时用当前高亮」）。
  //    若按值传递，窗口内的 MoveHighlight 只改副本，
  //    宿主永远看到 highlighted()==0（实测症状）。
  //    生命周期由宿主保证：ViewModel 必须在窗口销毁前存活。
  void SetViewModel(CandidateListViewModel* model);
  void SetViewModel(CandidateListViewModel* model, bool sync_visibility);
  // 便捷重载：拷贝一份（宿主不关心高亮时可用）。
  void SetViewModelCopy(const CandidateListViewModel& model);

  // ---- 显示 ----

  // 按 ViewModel 的 visible() 显示或隐藏。
  void SyncVisibility();
  void Show(bool show);
  bool visible() const { return visible_; }

  // 定位到插入点附近（屏幕物理像素）。
  void PositionAtCaret(POINT caret, WindowPlacement placement);
  void PositionAtCaret(const RECT& caret, WindowPlacement placement);

  // DPI / 显示器变化。
  void OnDpiChanged();

  // ---- 交互（供宿主与测试调用，也可由窗口消息触发）----

  // 键盘上下移动高亮。返回是否移动。
  bool MoveHighlight(int delta);
  // 数字键选择（display 为1-based 展示序号）。返回是否选中。
  bool PickByDisplayIndex(uint32_t display);
  // 鼠标点击选择。参数是**客户区**坐标。返回是否选中。
  bool PickAtPoint(POINT client_pt);
  // 在按内容宽度划分的候选行之间移动。
  bool RequestNextPage();
  bool RequestPrevPage();

  // ---- 诊断 ----

  const UiTheme& theme() const { return theme_; }
  void SetTheme(const UiTheme& theme);
  unsigned int dpi() const { return dpi_; }
  size_t visible_candidate_count() const {
    return model_ != nullptr ? model_->size() : 0;
  }
  uint32_t highlighted() const {
    return model_ != nullptr ? model_->highlighted_page_index() : 0;
  }
  // 候选的屏幕矩形（测试与自动化用；未显示时返回 false）。
  bool CandidateRect(size_t page_index, RECT* out) const;
  std::function<void()> load_more;
  bool appending = false;
  bool MoveRow(int delta);
  int DisplayIndex(size_t index) const;
  size_t active_row() const { return active_row_; }
  bool expanded() const { return expanded_; }
  const std::wstring& DisplayText(size_t index) const { return display_texts_.at(index); }

 private:
  static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wparam,
                                  LPARAM lparam);
  LRESULT HandleMessage(UINT msg, WPARAM wparam, LPARAM lparam);

  void RecalculateSize();
  void Invalidate();
  int DipToPx(int dip) const;
  // 计算第 i 个候选在客户区的矩形。
  bool LayoutCandidate(size_t page_index, RECT* out) const;
  // 测量文本宽度。
  int MeasureText(HDC dc, const std::wstring& text) const;
  void CreateFontFor(HFONT* out) const;
  void EnsureFonts();
  void EnsureSurface(HDC screen, int width, int height);
  void EnsureCornerMask(int width, int height, int radius_px);
  void ReleasePaintCache();

  HWND hwnd_ = nullptr;
  UiTheme theme_;
  CandidateListViewModel* model_ = nullptr;   // 不拥有，由宿主保证生命周期
  CandidateListViewModel model_storage_;  // SetViewModelCopy 时使用
  ICandidateWindowSink* sink_ = nullptr;
  unsigned int dpi_ = 96;
  bool visible_ = false;
  bool hovered_ = false;   // 鼠标悬停，用于临时高亮
  int hovered_index_ = -1;

  // 横排布局缓存：绘制与命中测试必须共用同一份尺寸，
  // 否则会出现「看到的项和点中的项不是同一个」。
  struct CachedLayout {
    std::vector<int> widths;
    std::vector<size_t> rows;
    std::vector<std::wstring> texts;
    bool valid = false;
  };
  CachedLayout collapsed_layout_, expanded_layout_;
  std::vector<int> item_widths_;
  size_t layout_count_ = 0;   // 当前页全部候选
  int row_height_px_ = 0;
  std::vector<size_t> row_starts_;
  std::vector<std::wstring> display_texts_;
  size_t active_row_ = 0, scroll_row_ = 0;
  bool expanded_ = false;
  std::vector<std::wstring> previous_texts_;

  // 按键线程上复用。尺寸或 DPI 变了才重建，避免每帧创建字体、位图和圆角遮罩。
  HFONT font_ = nullptr;
  HFONT number_font_ = nullptr;
  HFONT symbol_font_ = nullptr;
  int font_key_ = 0;
  HDC surface_dc_ = nullptr;
  HBITMAP surface_bitmap_ = nullptr;
  void* surface_pixels_ = nullptr;
  int surface_w_ = 0;
  int surface_h_ = 0;
  std::vector<uint8_t> corner_alpha_;
  int mask_w_ = 0;
  int mask_h_ = 0;
  int mask_radius_ = 0;
};

}  // namespace focus

#endif  // FOCUS_UI_CANDIDATE_WINDOW_H_
