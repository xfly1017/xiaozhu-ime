// ui/CandidateWindow.cpp
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include "ui/CandidateWindow.h"

#include <algorithm>

#include <windowsx.h>  // GET_X_LPARAM / GET_Y_LPARAM

#include "common/Logger.h"

#include <cmath>
#include <cstdint>
#include <vector>
#include <map>

namespace focus {
namespace {

constexpr wchar_t kClassName[] = L"FocusCandidateWindowV2";

}  // namespace

CandidateWindow::CandidateWindow() = default;

CandidateWindow::~CandidateWindow() {
  Destroy();
}

bool CandidateWindow::Create(HINSTANCE instance, HWND owner) {
  WNDCLASSEXW wc = {};
  wc.cbSize = sizeof(wc);
  wc.style = 0;
  wc.lpfnWndProc = &CandidateWindow::WndProc;
  wc.hInstance = instance;
  wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = nullptr;  // 自绘
  wc.lpszClassName = kClassName;
  wc.hIcon = ::LoadIconW(nullptr, IDI_APPLICATION);
  wc.hIconSm = wc.hIcon;

  if (::RegisterClassExW(&wc) == 0) {
    const DWORD err = ::GetLastError();
    if (err != ERROR_CLASS_ALREADY_EXISTS) return false;
  }

  // ⚠️ WS_EX_NOACTIVATE：窗口显示时不激活，输入焦点留在宿主编辑控件。
  //    这是输入法候选窗的基本要求（否则用户的输入会打到候选窗上）。
  hwnd_ = ::CreateWindowExW(
      WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
      kClassName, L"", WS_POPUP, 0, 0, 10, 10, owner, nullptr, instance,
      this);
  if (hwnd_ == nullptr) {
    FOCUS_LOG_ERROR("candidate_window",
                    "CreateWindowExW 失败, GetLastError=%lu owner=%p",
                    static_cast<unsigned long>(::GetLastError()),
                    static_cast<void*>(owner));
    return false;
  }

  dpi_ = ::GetDpiForWindow(hwnd_);
  if (dpi_ == 0) dpi_ = 96;
  return true;
}

void CandidateWindow::ReleasePaintCache() {
  if (surface_bitmap_ != nullptr) {
    ::DeleteObject(surface_bitmap_);
    surface_bitmap_ = nullptr;
  }
  if (surface_dc_ != nullptr) {
    ::DeleteDC(surface_dc_);
    surface_dc_ = nullptr;
  }
  surface_pixels_ = nullptr;
  surface_w_ = 0;
  surface_h_ = 0;
  if (font_ != nullptr) { ::DeleteObject(font_); font_ = nullptr; }
  if (number_font_ != nullptr) { ::DeleteObject(number_font_); number_font_ = nullptr; }
  if (symbol_font_ != nullptr) { ::DeleteObject(symbol_font_); symbol_font_ = nullptr; }
  font_key_ = 0;
  corner_alpha_.clear();
  mask_w_ = mask_h_ = mask_radius_ = 0;
}

void CandidateWindow::EnsureFonts() {
  const int key = static_cast<int>(dpi_) * 1000 + theme_.font_size_pt;
  if (font_ != nullptr && font_key_ == key) return;
  if (font_ != nullptr) ::DeleteObject(font_);
  if (number_font_ != nullptr) ::DeleteObject(number_font_);
  if (symbol_font_ != nullptr) ::DeleteObject(symbol_font_);
  CreateFontFor(&font_);
  number_font_ = ::CreateFontW(
      -::MulDiv(theme_.font_size_pt * 4 / 5, static_cast<int>(dpi_), 72),
      0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
      DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
  symbol_font_ = ::CreateFontW(
      -DipToPx(19), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
      DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI Symbol");
  font_key_ = key;
}

void CandidateWindow::EnsureSurface(HDC screen, int width, int height) {
  if (surface_dc_ != nullptr && surface_bitmap_ != nullptr &&
      surface_pixels_ != nullptr && surface_w_ == width && surface_h_ == height) {
    return;
  }
  if (surface_bitmap_ != nullptr) {
    ::DeleteObject(surface_bitmap_);
    surface_bitmap_ = nullptr;
  }
  if (surface_dc_ == nullptr) surface_dc_ = ::CreateCompatibleDC(screen);
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = width;
  info.bmiHeader.biHeight = -height;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  surface_pixels_ = nullptr;
  surface_bitmap_ = ::CreateDIBSection(screen, &info, DIB_RGB_COLORS, &surface_pixels_, nullptr, 0);
  surface_w_ = width;
  surface_h_ = height;
}

void CandidateWindow::EnsureCornerMask(int width, int height, int radius_px) {
  if (mask_w_ == width && mask_h_ == height && mask_radius_ == radius_px &&
      corner_alpha_.size() == static_cast<size_t>(width) * static_cast<size_t>(height)) {
    return;
  }
  corner_alpha_.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 255);
  const double r = radius_px / 2.0;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const double dx = std::abs(x + 0.5 - width / 2.0) - (width / 2.0 - r);
      const double dy = std::abs(y + 0.5 - height / 2.0) - (height / 2.0 - r);
      const double distance = std::hypot((std::max)(0.0, dx), (std::max)(0.0, dy)) +
                              (std::min)((std::max)(dx, dy), 0.0) - r;
      corner_alpha_[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)] =
          static_cast<uint8_t>(255 * (std::clamp)(0.5 - distance, 0.0, 1.0));
    }
  }
  mask_w_ = width;
  mask_h_ = height;
  mask_radius_ = radius_px;
}

void CandidateWindow::Destroy() {
  ReleasePaintCache();
  if (hwnd_ != nullptr) {
    // 先解除 GWLP_USERDATA，避免 WM_DESTROY 之后消息仍回调到 this
    ::SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
    ::DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
  visible_ = false;
  hovered_ = false;
  hovered_index_ = -1;
}

void CandidateWindow::SetViewModel(CandidateListViewModel* model) {
  SetViewModel(model, true);
}

void CandidateWindow::SetViewModel(CandidateListViewModel* model, bool sync_visibility) {
  model_ = model;
  hovered_ = false;
  hovered_index_ = -1;
  RecalculateSize();
  if (sync_visibility) SyncVisibility();
}

void CandidateWindow::SetViewModelCopy(const CandidateListViewModel& model) {
  model_storage_ = model;
  SetViewModel(&model_storage_);
}

void CandidateWindow::SyncVisibility() {
  if (model_ == nullptr) {
    Show(false);
    return;
  }
  Show(model_->visible() && !model_->empty());
}

void CandidateWindow::Show(bool show) {
  if (!alive()) return;
#ifdef FOCUS_TEST_NO_SHOW
  // L1 验证专用（CMake 选项 FOCUS_TEST_NO_SHOW，默认关闭）。
  // 只同步内部状态，**一次 Win32 显示调用都不做** —— 测试要能跑到
  // "窗口已显示时保持原位" 这类分支，同时屏幕上不能真的出现窗口。
  visible_ = show;
  if (!show) {
    active_row_ = scroll_row_ = 0;
    expanded_ = false;
    previous_texts_.clear();
    hovered_ = false;
    hovered_index_ = -1;
  }
  return;
#endif
  if (show) {
    Invalidate();
    if (!visible_) {
      ::ShowWindow(hwnd_, SW_SHOWNOACTIVATE);  // 不抢焦点
      ::SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOACTIVATE);
      visible_ = true;
      ::UpdateWindow(hwnd_);
    }
  } else {
    if (visible_) ::ShowWindow(hwnd_, SW_HIDE);
    active_row_ = scroll_row_ = 0;
    expanded_ = false;
    previous_texts_.clear();
    visible_ = false;
    hovered_ = false;
    hovered_index_ = -1;
  }
}

int CandidateWindow::DipToPx(int dip) const {
  return ::MulDiv(dip, static_cast<int>(dpi_), 96);
}

void CandidateWindow::CreateFontFor(HFONT* out) const {
  const int font_height =
      -::MulDiv(theme_.font_size_pt, static_cast<int>(dpi_), 72);
  *out = ::CreateFontW(
      font_height, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
      DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
}

int CandidateWindow::MeasureText(HDC dc, const std::wstring& text) const {
  if (dc == nullptr || text.empty()) return 0;
  SIZE size{};
  ::GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()),
                          &size);
  return size.cx;
}

void CandidateWindow::RecalculateSize() {
  item_widths_.clear(); row_starts_.clear(); display_texts_.clear();
  layout_count_ = 0;
  if (!alive() || !model_ || model_->empty()) return;
  std::vector<std::wstring> texts;
  for (const auto& item : model_->items()) texts.push_back(item.text);
  if (texts != previous_texts_) {
    if (!appending) {
      active_row_ = scroll_row_ = 0;
      expanded_ = false;
      model_->SetHighlighted(0);
    }
    previous_texts_ = texts;
    collapsed_layout_.valid = expanded_layout_.valid = false;
  }
  const int pad = DipToPx(theme_.padding_dip), gap = DipToPx(theme_.item_spacing_dip);
  const int width = DipToPx(theme_.max_width_dip);
  row_height_px_ = MulDiv(theme_.font_size_pt, dpi_, 72) + DipToPx(theme_.line_spacing_dip + (expanded_ ? 8 : 0));
  auto& cached = expanded_ ? expanded_layout_ : collapsed_layout_;
  if (!cached.valid) {
  EnsureFonts();
  HDC dc = GetDC(nullptr);
  auto old = SelectObject(dc, font_);
  const int overhead = DipToPx(theme_.item_padding_dip * 2 + 4) + MeasureText(dc, L"8");
  const bool expanded = expanded_;
  std::map<std::wstring, int> measured_widths;
  auto measure = [&](const std::wstring& text) {
    const auto found = measured_widths.find(text);
    if (found != measured_widths.end()) return found->second;
    const int measured = MeasureText(dc, text);
    measured_widths.emplace(text, measured);
    return measured;
  };
  size_t first_row_end = texts.size();
  for (int pass = 0; pass < (expanded ? 2 : 1); ++pass) {
  const bool expanded_layout = pass == 1;
  const int reserved = DipToPx(expanded_layout ? 8 : 78);
  const int available = (std::max)(1, width - pad * 2 - reserved - overhead);
  const auto collapsed_widths = item_widths_;
  const auto collapsed_texts = display_texts_;
  item_widths_.clear(); row_starts_.clear(); display_texts_.clear();
  int used = 0, count = 0;
  row_starts_.push_back(0);
  for (size_t i = 0; i < texts.size(); ++i) {
    const auto& text = texts[i];
    std::vector<std::wstring> chars;
    for (size_t at = 0; at < text.size();) {
      size_t n = text[at] >= 0xd800 && text[at] <= 0xdbff && at + 1 < text.size() && text[at+1] >= 0xdc00 && text[at+1] <= 0xdfff ? 2 : 1;
      chars.push_back(text.substr(at,n)); at += n;
    }
    auto shorten = [&](size_t front, size_t back) {
      std::wstring value;
      for (size_t j=0;j<front;++j) value += chars[j];
      value += L"…";
      for (size_t j=chars.size()-back;j<chars.size();++j) value += chars[j];
      return value;
    };
    std::wstring shown = text;
    if (measure(shown) > available || chars.size() > 24) {
      size_t front = (std::min)(size_t(12), chars.size()/2);
      size_t back = (std::min)(size_t(12), chars.size()-front);
      shown = shorten(front,back);
      while (measure(shown) > available && (front || back)) {
        if (front >= back && front) --front; else if (back) --back;
        shown = shorten(front,back);
      }
    }
    int item_width = overhead + (expanded_layout ? (std::max)(measure(L"三个字"), measure(shown)) : measure(shown));
    if (expanded_layout && first_row_end <= 6 && i < first_row_end) {
      item_width = collapsed_widths[i]; shown = collapsed_texts[i];
    }
    if (count && (used + gap + item_width > width-pad*2-reserved ||
                  count == (expanded_layout ? 6 : 9) ||
                  (expanded_layout && first_row_end <= 6 && i == first_row_end))) {
      row_starts_.push_back(i); used = count = 0;
    }
    used += item_width + (count ? gap : 0); ++count;
    item_widths_.push_back(item_width); display_texts_.push_back(shown);
  }
  if (!expanded_layout && row_starts_.size() > 1) first_row_end = row_starts_[1];
  }
  SelectObject(dc,old); ReleaseDC(nullptr,dc);
  cached.widths = item_widths_;
  cached.rows = row_starts_;
  cached.texts = display_texts_;
  cached.valid = true;
  } else {
    item_widths_ = cached.widths;
    row_starts_ = cached.rows;
    display_texts_ = cached.texts;
  }
  layout_count_ = texts.size();
  active_row_ = (std::min)(active_row_,row_starts_.size()-1);
  const size_t visible = expanded_ ? (std::min)(size_t(5),row_starts_.size()) : 1;
  scroll_row_ = (std::min)(scroll_row_,row_starts_.size()-visible);
  if (!expanded_) scroll_row_ = active_row_;
  const int height = int(visible) * row_height_px_ + pad * 2;
  RECT current{};
  if (!GetWindowRect(hwnd_, &current) ||
      current.right - current.left != width || current.bottom - current.top != height) {
    SetWindowPos(hwnd_, nullptr, 0, 0, width, height,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  }
  SCROLLINFO info{sizeof(info),SIF_RANGE|SIF_PAGE|SIF_POS};
  info.nMax = int(row_starts_.size())-1; info.nPage = UINT(visible); info.nPos = int(scroll_row_);
  SetScrollInfo(hwnd_,SB_VERT,&info,TRUE);
  ShowScrollBar(hwnd_,SB_VERT,FALSE);
}

bool CandidateWindow::LayoutCandidate(size_t index, RECT* out) const {
  if (!alive() || !out || index >= item_widths_.size() || row_starts_.empty()) return false;
  const size_t row = size_t(std::upper_bound(row_starts_.begin(),row_starts_.end(),index)-row_starts_.begin()-1);
  const size_t visible = expanded_ ? (std::min)(size_t(5),row_starts_.size()) : 1;
  if (row < scroll_row_ || row >= scroll_row_+visible) return false;
  int x = DipToPx(theme_.padding_dip);
  for (size_t i=row_starts_[row];i<index;++i) x += item_widths_[i]+DipToPx(theme_.item_spacing_dip);
  const int y = DipToPx(theme_.padding_dip)+int(row-scroll_row_)*row_height_px_;
  *out = {x,y,x+item_widths_[index],y+row_height_px_}; return true;
}

int CandidateWindow::DisplayIndex(size_t index) const {
  if (row_starts_.empty() || active_row_ >= row_starts_.size()) return 0;
  const size_t start = row_starts_[active_row_];
  const size_t end = active_row_+1<row_starts_.size()?row_starts_[active_row_+1]:layout_count_;
  return index >= start && index < end ? int(index-start+1) : 0;
}

bool CandidateWindow::MoveRow(int delta) {
  if (!model_ || row_starts_.empty()) return false;
  if (delta>0) {
    if (load_more && (!expanded_ || active_row_ + 2 >= row_starts_.size())) load_more();
    if (!expanded_) { expanded_=true; RecalculateSize(); }
    if(active_row_+1<row_starts_.size()) ++active_row_;
  }
  else if(active_row_) { --active_row_; if(!active_row_) expanded_=false; }
  const size_t visible = expanded_ ? (std::min)(size_t(5),row_starts_.size()) : 1;
  if(active_row_<scroll_row_) scroll_row_=active_row_;
  if(active_row_>=scroll_row_+visible) scroll_row_=active_row_-visible+1;
  RecalculateSize();
  model_->SetHighlighted(uint32_t(row_starts_[active_row_]));
  Invalidate(); return true;
}

bool CandidateWindow::CandidateRect(size_t page_index, RECT* out) const {
  return LayoutCandidate(page_index, out);
}

void CandidateWindow::Invalidate() {
  if (alive()) ::InvalidateRect(hwnd_, nullptr, FALSE);
}

void CandidateWindow::PositionAtCaret(POINT caret, WindowPlacement placement) {
  const RECT anchor{caret.x, caret.y - DipToPx(20), caret.x + 1, caret.y};
  PositionAtCaret(anchor, placement);
}

void CandidateWindow::PositionAtCaret(const RECT& caret, WindowPlacement placement) {
  if (!alive()) return;

  RECT self{};
  ::GetWindowRect(hwnd_, &self);
  const int w = self.right - self.left;
  const int h = self.bottom - self.top;

  // ⚠️ 多显示器：用光标所在显示器的工作区判定可用空间，
  //    不能用主显示器（否则副屏上的候选会被夹回主屏范围）。
  HMONITOR mon = ::MonitorFromRect(&caret, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi = {};
  mi.cbSize = sizeof(mi);
  ::GetMonitorInfoW(mon, &mi);

  const auto origin = CandidateOrigin(caret, {w, h}, mi.rcWork, DipToPx(4), placement);
  const int x = origin.x, y = origin.y;

  if (self.left == x && self.top == y) return;
  ::SetWindowPos(hwnd_, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
}

void CandidateWindow::OnDpiChanged() {
  collapsed_layout_.valid = expanded_layout_.valid = false;
  if (alive()) {
    dpi_ = ::GetDpiForWindow(hwnd_);
    if (dpi_ == 0) dpi_ = 96;
  }
  RecalculateSize();
  Invalidate();
}

void CandidateWindow::SetTheme(const UiTheme& theme) {
  theme_ = theme;
  collapsed_layout_.valid = expanded_layout_.valid = false;
  RecalculateSize();
  Invalidate();
}

bool CandidateWindow::MoveHighlight(int delta) {
  if (model_ == nullptr) return false;
  const bool moved = model_->MoveHighlight(delta);
  if (moved && !row_starts_.empty()) {
    const size_t index=model_->highlighted_page_index();
    active_row_=size_t(std::upper_bound(row_starts_.begin(),row_starts_.end(),index)-row_starts_.begin()-1);
    const size_t visible=expanded_?(std::min)(size_t(5),row_starts_.size()):1;
    if(active_row_<scroll_row_) scroll_row_=active_row_;
    if(active_row_>=scroll_row_+visible) scroll_row_=active_row_-visible+1;
    RecalculateSize(); Invalidate();
  }
  return moved;
}

bool CandidateWindow::PickByDisplayIndex(uint32_t display) {
  if (model_ == nullptr) return false;
  if(row_starts_.empty() || display == 0) return false;
  const size_t index = row_starts_[active_row_]+display-1;
  if(index >= model_->size() || DisplayIndex(index) != int(display)) return false;
  if (sink_ != nullptr) sink_->OnCandidatePicked(uint32_t(index));
  return true;
}

bool CandidateWindow::RequestNextPage() { return MoveRow(1); }
bool CandidateWindow::RequestPrevPage() { return MoveRow(-1); }

LRESULT CALLBACK CandidateWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp,
                                          LPARAM lp) {
  CandidateWindow* self = nullptr;
  if (msg == WM_NCCREATE) {
    auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
    self = static_cast<CandidateWindow*>(cs->lpCreateParams);
    ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  } else {
    self = reinterpret_cast<CandidateWindow*>(
        ::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  }
  if (self != nullptr) return self->HandleMessage(msg, wp, lp);
  // ⚠️ 用参数 hwnd（不是成员 hwnd_）：创建阶段成员还未赋值。
  return ::DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CandidateWindow::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    // ⚠️ 必须显式处理 WM_NCCREATE 并返回 TRUE。
    //    没有这一分支时会落到 default，而 default 里用的是成员 hwnd_，
    //    此时它还没被 CreateWindowExW 赋值（仍是 nullptr），
    //    DefWindowProcW(nullptr, ...) 返回 0 →
    //    CreateWindowExW 以 ERROR_INVALID_WINDOW_HANDLE(1400) 失败。
    //    这是 G1 遗留的缺陷：当时从未真正创建过窗口，所以没暴露。
    case WM_NCCREATE:
      return TRUE;

    case WM_PAINT: {
      if (model_ == nullptr) {
        PAINTSTRUCT empty;
        ::BeginPaint(hwnd_, &empty);
        ::EndPaint(hwnd_, &empty);
        return 0;
      }
      PAINTSTRUCT ps;
      HDC paint_dc = ::BeginPaint(hwnd_, &ps);
      HDC dc = paint_dc;
      if (dc == nullptr) {
        ::EndPaint(hwnd_, &ps);
        return 0;
      }
      RECT rc;
      ::GetClientRect(hwnd_, &rc);

      const int w=rc.right, h=rc.bottom;
      if (w <= 0 || h <= 0) { EndPaint(hwnd_, &ps); return 0; }
      EnsureFonts();
      EnsureSurface(paint_dc, w, h);
      if (surface_dc_ == nullptr || surface_bitmap_ == nullptr || surface_pixels_ == nullptr) {
        EndPaint(hwnd_, &ps); return 0;
      }
      dc = surface_dc_;
      auto saved_bitmap = SelectObject(dc, surface_bitmap_);
      void* pixels = surface_pixels_;
      HBRUSH fill=CreateSolidBrush(theme_.background); FillRect(dc,&rc,fill); DeleteObject(fill);
      HBRUSH bg = ::CreateSolidBrush(theme_.background);
      HPEN border = ::CreatePen(PS_SOLID, 1, theme_.border);
      HGDIOBJ old_brush = ::SelectObject(dc, bg);
      HGDIOBJ old_pen = ::SelectObject(dc, border);
      const int radius = DipToPx(theme_.corner_radius_dip);
      ::RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
      ::SelectObject(dc, old_pen);
      ::SelectObject(dc, old_brush);
      ::DeleteObject(border);
      ::DeleteObject(bg);

      const int font_px =
          ::MulDiv(theme_.font_size_pt, static_cast<int>(dpi_), 72);
      HGDIOBJ old = ::SelectObject(dc, font_);
      ::SetBkMode(dc, TRANSPARENT);

      const int line_h = row_height_px_ > 0 ? row_height_px_ : font_px;
      const int inner = DipToPx(theme_.item_padding_dip);
      const int index_width = MeasureText(dc, L"8");
      TEXTMETRICW metrics{}; GetTextMetricsW(dc,&metrics);

      // ⚠️ 拼音不再画在窗口里 —— 它已经进入文档的组合态（ITfComposition），
      //    由编辑控件在光标处渲染。窗口只负责候选本身。
      for (size_t i = 0; i < layout_count_ && i < model_->size(); ++i) {
        const auto& c = model_->items()[i];
        RECT row{};
        if (!LayoutCandidate(i, &row)) continue;
        const int item_text_y = row.top + (line_h - metrics.tmHeight) / 2;

        const bool is_selected = (i == model_->highlighted_page_index());
        if (is_selected) {
          // 圆角高亮比直角色块更接近主流输入法的观感。
          HBRUSH hl_brush = ::CreateSolidBrush(theme_.highlight_background);
          HPEN hl_pen = ::CreatePen(PS_SOLID, 1, theme_.highlight_background);
          HGDIOBJ prev_brush = ::SelectObject(dc, hl_brush);
          HGDIOBJ prev_pen = ::SelectObject(dc, hl_pen);
          const int hl_radius = DipToPx(12);
          ::RoundRect(dc, row.left, row.top, row.right, row.bottom, hl_radius,
                      hl_radius);
          ::SelectObject(dc, prev_pen);
          ::SelectObject(dc, prev_brush);
          ::DeleteObject(hl_pen);
          ::DeleteObject(hl_brush);
        }

        wchar_t idx_buf[8] = {};
        const int display = DisplayIndex(i);
        const int idx_len = display ? ::swprintf(idx_buf,8,L"%d",display) : 0;
        if (idx_len > 0) {
          ::SetTextColor(dc, is_selected ? theme_.text_highlight
                                         : theme_.page_indicator);
          auto saved_font=SelectObject(dc,number_font_); TEXTMETRICW number_metrics{}; GetTextMetricsW(dc,&number_metrics);
          ::TextOutW(dc, row.left + inner, row.top+(line_h-number_metrics.tmHeight)/2, idx_buf, idx_len);
          SelectObject(dc,saved_font);
        }

        const int text_x = row.left + inner + index_width + DipToPx(4);
        ::SetTextColor(dc, is_selected ? theme_.text_selected : theme_.text);
        ::TextOutW(dc, text_x, item_text_y, display_texts_[i].c_str(),
                   static_cast<int>(display_texts_[i].size()));
        if (!c.comment.empty()) {
          const int comment_x =
              text_x + MeasureText(dc, c.text) + DipToPx(4);
          ::SetTextColor(dc, theme_.page_indicator);
          ::TextOutW(dc, comment_x, item_text_y, c.comment.c_str(),
                     static_cast<int>(c.comment.size()));
        }
      }

      if (expanded_) {
        HPEN lines = CreatePen(PS_SOLID,1,RGB(238,238,238));
        auto saved = SelectObject(dc,lines);
        for (int r=1;r<5 && r<int(row_starts_.size());++r) {
          const int y=DipToPx(theme_.padding_dip)+r*row_height_px_;
          MoveToEx(dc,DipToPx(4),y,nullptr); LineTo(dc,rc.right-DipToPx(8),y);
        }
        SelectObject(dc,saved); DeleteObject(lines);
        if(row_starts_.size()>5) {
          const int track=rc.bottom-DipToPx(12);
          const int thumb=(std::max)(DipToPx(16),track*5/int(row_starts_.size()));
          const int top=DipToPx(6)+(track-thumb)*int(scroll_row_)/int(row_starts_.size()-5);
          RECT bar{rc.right-DipToPx(6),top,rc.right-DipToPx(3),top+thumb};
          HBRUSH brush=CreateSolidBrush(RGB(218,218,218)); FillRect(dc,&bar,brush); DeleteObject(brush);
        }
      }
      if (!expanded_) {
      if (hovered_index_ == -2) {
        HBRUSH brush=CreateSolidBrush(RGB(242,242,242));
        auto saved=SelectObject(dc,brush); auto pen=SelectObject(dc,GetStockObject(NULL_PEN));
        RoundRect(dc,rc.right-DipToPx(38),DipToPx(4),rc.right-DipToPx(3),row_height_px_+DipToPx(4),DipToPx(10),DipToPx(10));
        SelectObject(dc,pen); SelectObject(dc,saved); DeleteObject(brush);
      }
      const int button_y = DipToPx(theme_.padding_dip)+row_height_px_/2;
      HPEN control_pen = CreatePen(PS_SOLID,(std::max)(2,DipToPx(2)),RGB(145,145,145));
      auto previous_pen = SelectObject(dc,control_pen);
      POINT chevron[]{{rc.right-DipToPx(63),button_y-DipToPx(2)}, {rc.right-DipToPx(58),button_y+DipToPx(3)}, {rc.right-DipToPx(53),button_y-DipToPx(2)}};
      Polyline(dc,chevron,3);
      SelectObject(dc,previous_pen); DeleteObject(control_pen);
      HPEN divider=CreatePen(PS_SOLID,1,RGB(238,238,238)); previous_pen=SelectObject(dc,divider);
      MoveToEx(dc,rc.right-DipToPx(40),DipToPx(8),nullptr); LineTo(dc,rc.right-DipToPx(40),DipToPx(32));
      SelectObject(dc,previous_pen); DeleteObject(divider);
      auto previous_font=SelectObject(dc,symbol_font_); SetTextColor(dc,RGB(145,145,145));
      RECT settings_button{rc.right-DipToPx(38),DipToPx(4),rc.right-DipToPx(2),DipToPx(4)+row_height_px_};
      DrawTextW(dc,L"⌘",1,&settings_button,DT_SINGLELINE|DT_VCENTER|DT_CENTER);
      SelectObject(dc,previous_font);
      }
      ::SelectObject(dc, old);
      EnsureCornerMask(w, h, DipToPx(theme_.corner_radius_dip));
      auto* rgba=static_cast<uint32_t*>(pixels);
      for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
        const uint32_t a=corner_alpha_[static_cast<size_t>(y)*static_cast<size_t>(w)+static_cast<size_t>(x)];
        const uint32_t c=rgba[y*w+x];
        rgba[y*w+x]=(a<<24)|((((c>>16)&255)*a/255)<<16)|((((c>>8)&255)*a/255)<<8)|((c&255)*a/255);
      }
      RECT screen_rect{}; GetWindowRect(hwnd_,&screen_rect); POINT origin{screen_rect.left,screen_rect.top}, source{}; SIZE size{w,h};
      BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
      UpdateLayeredWindow(hwnd_,paint_dc,&origin,&size,dc,&source,0,&blend,ULW_ALPHA);
      SelectObject(dc,saved_bitmap);
      ::EndPaint(hwnd_, &ps);
      return 0;
    }

    case WM_DPICHANGED:
      dpi_ = LOWORD(wp);
      if (dpi_ == 0) dpi_ = 96;
      RecalculateSize();
      return 0;

    case WM_NCHITTEST: {
      // 命中候选区域时接收鼠标消息，窗口保持非激活状态。
      if (visible_) return HTCLIENT;
      return HTTRANSPARENT;
    }

    case WM_MOUSEACTIVATE:
      return MA_NOACTIVATE;

    case WM_LBUTTONDOWN: {
      if (!visible_ || model_ == nullptr) return 0;
      POINT pt;
      pt.x = GET_X_LPARAM(lp);
      pt.y = GET_Y_LPARAM(lp);
      RECT client{}; GetClientRect(hwnd_,&client);
      if(expanded_ && row_starts_.size()>5 && pt.x>=client.right-DipToPx(8)) {
        scroll_row_=size_t((std::clamp)(int(pt.y),0,int(client.bottom)))*(row_starts_.size()-5)/(std::max)(1,int(client.bottom));
        RecalculateSize(); Invalidate(); return 0;
      }
      if(!expanded_ && pt.y < row_height_px_+DipToPx(4) && pt.x >= client.right-DipToPx(40)) { if(sink_) sink_->OnSettingsRequested(); return 0; }
      if(!expanded_ && pt.y < row_height_px_+DipToPx(4) && pt.x >= client.right-DipToPx(76)) { MoveRow(1); return 0; }
      PickAtPoint(pt);
      return 0;
    }

    case WM_MOUSEMOVE: {
      if (!visible_) return 0;
      POINT pt;
      pt.x = GET_X_LPARAM(lp);
      pt.y = GET_Y_LPARAM(lp);
      if (model_ == nullptr) return 0;
      TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd_,0}; TrackMouseEvent(&tracking);
      RECT client{}; GetClientRect(hwnd_,&client);
      int found = !expanded_ && pt.x >= client.right-DipToPx(40) && pt.y < row_height_px_+DipToPx(4) ? -2 : -1;
      SetCursor(LoadCursorW(nullptr,found == -2 ? IDC_HAND : IDC_ARROW));
      for (size_t i = 0; i < model_->size(); ++i) {
        RECT r;
        if (LayoutCandidate(i, &r) && ::PtInRect(&r, pt)) {
          found = static_cast<int>(i);
          break;
        }
      }
      if (found != hovered_index_) {
        hovered_index_ = found;
        hovered_ = found >= 0;
        Invalidate();
      }
      return 0;
    }

    case WM_MOUSEWHEEL:
      MoveRow(GET_WHEEL_DELTA_WPARAM(wp)<0?1:-1); return 0;
    case WM_VSCROLL: {
      SCROLLINFO info{sizeof(info),SIF_ALL}; GetScrollInfo(hwnd_,SB_VERT,&info);
      if(LOWORD(wp)==SB_THUMBTRACK) scroll_row_=size_t((std::max)(0,info.nTrackPos));
      else if(LOWORD(wp)==SB_LINEUP && scroll_row_) --scroll_row_;
      else if(LOWORD(wp)==SB_LINEDOWN) ++scroll_row_;
      RecalculateSize(); Invalidate(); return 0;
    }
    case WM_MOUSELEAVE:
      hovered_ = false;
      hovered_index_ = -1;
      Invalidate();
      return 0;

    case WM_KEYDOWN: {
      // 宿主若把按键转发给候选窗（TSF 场景），这里做键盘导航。
      if (model_ == nullptr) return ::DefWindowProcW(hwnd_, msg, wp, lp);
      switch (wp) {
        case VK_LEFT:  MoveHighlight(-1); return 0;
        case VK_RIGHT: MoveHighlight(1);  return 0;
        case VK_UP:    MoveRow(-1); return 0;
        case VK_DOWN:  MoveRow(1);  return 0;
        case VK_PRIOR: RequestPrevPage(); return 0;
        case VK_NEXT:  RequestNextPage(); return 0;
        case VK_SPACE:
        case VK_RETURN: {
          const uint32_t idx = model_->highlighted_page_index();
          if (sink_ != nullptr) sink_->OnCandidatePicked(idx);
          return 0;
        }
        default:
          if (wp >= '1' && wp <= '9') {
            PickByDisplayIndex(static_cast<uint32_t>(wp - '0'));
            return 0;
          }
          break;
      }
      return ::DefWindowProcW(hwnd_, msg, wp, lp);
    }

    case WM_SETFOCUS:
    case WM_KILLFOCUS:
      Invalidate();
      return 0;

    case WM_ERASEBKGND:
      return 1;  // 全部自绘

    case WM_DESTROY:
      hwnd_ = nullptr;
      visible_ = false;
      return 0;

    default:
      // ⚠️ 不能无条件用成员 hwnd_：在 WM_NCCREATE 阶段它尚未赋值。
      //    用 GWLP_USERDATA 里的 self 反查，或退回 lp 里的窗口句柄。
      return ::DefWindowProcW(
          (hwnd_ != nullptr) ? hwnd_ : ::GetParent(nullptr), msg, wp, lp);
  }
}

bool CandidateWindow::PickAtPoint(POINT client_pt) {
  if (!visible_ || model_ == nullptr) return false;
  for (size_t i = 0; i < model_->size(); ++i) {
    RECT r;
    if (LayoutCandidate(i, &r) && ::PtInRect(&r, client_pt)) {
      // 鼠标与键盘结果必须一致：都走 page_index
      if (sink_ != nullptr) sink_->OnCandidatePicked(static_cast<uint32_t>(i));
      return true;
    }
  }
  return false;
}

}  // namespace focus
