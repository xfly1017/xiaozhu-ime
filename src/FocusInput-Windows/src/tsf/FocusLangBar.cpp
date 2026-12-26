// tsf/FocusLangBar.cpp
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include "tsf/FocusLangBar.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "tsf/FocusGuids.h"
#include "tsf/FocusMenu.h"
#include "tsf/FocusProbe.h"

namespace focus {
namespace {

// GUID_LBI_INPUTMODE（msctf 约定）：系统认定的「输入法模式」条目。
// 任务栏那个「中/英」格就是它；Win8 起非此 GUID 的条目会被忽略。
constexpr GUID kModeItemGuid = {
    0x2c77a81e, 0x41cc, 0x4178,
    {0xa3, 0xa7, 0x5f, 0x8a, 0x98, 0x75, 0x68, 0xe6}};

constexpr COLORREF kAccent = RGB(24, 95, 165);   // 中文模式
constexpr COLORREF kMuted = RGB(110, 118, 128);  // 英文模式
constexpr int kIconSize = 32;  // 系统缩放到 16px 显示；给 32 留清晰度

// OCIDL 的连接点错误码。ocidl.h 在部分 SDK 配置下不导出这两个宏，
// 这里显式写值（与 ocidl.h 定义一致），避免为一个常量改编译配置。
constexpr HRESULT kConnectENoConnection =
    static_cast<HRESULT>(0x80040200L);
constexpr HRESULT kConnectEAdviselimit =
    static_cast<HRESULT>(0x80040201L);

// ---- 图标绘制 -------------------------------------------------------------
//
// 语言栏条目与托盘图标都只接受 HICON。做法：在 32bpp DIB 上以**白底**画
// 单色图形，再把「离白底多远」当作覆盖度转成 alpha —— 单色图形下这个换算
// 足够准，边缘也有抗锯齿。

struct Dib {
  HBITMAP bitmap = nullptr;
  HDC dc = nullptr;
  void* bits = nullptr;
};

bool CreateDib(int size, Dib* out) {
  HDC screen = ::GetDC(nullptr);
  if (screen == nullptr) return false;
  HDC mem = ::CreateCompatibleDC(screen);
  ::ReleaseDC(nullptr, screen);
  if (mem == nullptr) return false;

  BITMAPINFO info = {};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = size;
  info.bmiHeader.biHeight = -size;  // 负值 = 自上而下
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;

  void* bits = nullptr;
  HBITMAP bitmap =
      ::CreateDIBSection(mem, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (bitmap == nullptr || bits == nullptr) {
    if (bitmap != nullptr) ::DeleteObject(bitmap);
    ::DeleteDC(mem);
    return false;
  }
  ::SelectObject(mem, bitmap);
  out->bitmap = bitmap;
  out->dc = mem;
  out->bits = bits;
  return true;
}

void FillBackground(HDC dc, int size) {
  RECT rc{0, 0, size, size};
  HBRUSH brush = ::CreateSolidBrush(RGB(255, 255, 255));
  ::FillRect(dc, &rc, brush);
  ::DeleteObject(brush);
}

void DrawCenteredGlyph(HDC dc, int size, COLORREF color, const wchar_t* text) {
  LOGFONTW lf = {};
  lf.lfHeight = -(size * 7 / 8);
  lf.lfWeight = FW_BOLD;
  lf.lfCharSet = DEFAULT_CHARSET;
  lf.lfQuality = ANTIALIASED_QUALITY;
  ::lstrcpynW(lf.lfFaceName, L"Microsoft YaHei UI", LF_FACESIZE);
  HFONT font = ::CreateFontIndirectW(&lf);
  if (font == nullptr) {
    ::lstrcpynW(lf.lfFaceName, L"Segoe UI", LF_FACESIZE);
    font = ::CreateFontIndirectW(&lf);
  }
  if (font == nullptr) return;

  HGDIOBJ old_font = ::SelectObject(dc, font);
  ::SetBkMode(dc, TRANSPARENT);
  ::SetTextColor(dc, color);
  RECT rc{0, 0, size, size};
  ::DrawTextW(dc, text, -1, &rc,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
  ::SelectObject(dc, old_font);
  ::DeleteObject(font);
}

void DrawGearGlyph(HDC dc, int size, COLORREF color) {
  const int cx = size / 2;
  const int cy = size / 2;
  const int outer = size * 5 / 12;
  const int inner = outer * 2 / 3;
  constexpr int kTeeth = 8;
  constexpr double kTau = 6.283185307179586;

  std::vector<POINT> pts;
  pts.reserve(kTeeth * 4);
  for (int i = 0; i < kTeeth; ++i) {
    const double a = kTau * i / kTeeth;
    const double half = kTau / kTeeth * 0.30;
    auto polar = [&](double r, double ang) {
      POINT p{};
      p.x = cx + static_cast<int>(r * std::cos(ang));
      p.y = cy + static_cast<int>(r * std::sin(ang));
      return p;
    };
    pts.push_back(polar(inner, a - half));
    pts.push_back(polar(outer, a - half * 0.62));
    pts.push_back(polar(outer, a + half * 0.62));
    pts.push_back(polar(inner, a + half));
  }

  HBRUSH brush = ::CreateSolidBrush(color);
  HPEN pen = ::CreatePen(PS_SOLID, 1, color);
  HGDIOBJ old_brush = ::SelectObject(dc, brush);
  HGDIOBJ old_pen = ::SelectObject(dc, pen);
  ::Polygon(dc, pts.data(), static_cast<int>(pts.size()));
  ::SelectObject(dc, old_pen);
  ::SelectObject(dc, old_brush);
  ::DeleteObject(pen);
  ::DeleteObject(brush);

  // 中间挖空（白 → 转 alpha 后是透明）。
  const int hole = (std::max)(2, outer / 3);
  HBRUSH hole_brush = ::CreateSolidBrush(RGB(255, 255, 255));
  HPEN hole_pen = ::CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
  old_brush = ::SelectObject(dc, hole_brush);
  old_pen = ::SelectObject(dc, hole_pen);
  ::Ellipse(dc, cx - hole, cy - hole, cx + hole + 1, cy + hole + 1);
  ::SelectObject(dc, old_pen);
  ::SelectObject(dc, old_brush);
  ::DeleteObject(hole_pen);
  ::DeleteObject(hole_brush);
}

void DrawHanGlyph(HDC dc, int size, COLORREF color) {
  DrawCenteredGlyph(dc, size, color, L"中");
}

void DrawLatinGlyph(HDC dc, int size, COLORREF color) {
  DrawCenteredGlyph(dc, size, color, L"英");
}

using GlyphPainter = void (*)(HDC, int, COLORREF);

HICON RenderGlyphIcon(int size, GlyphPainter painter, COLORREF color) {
  if (size <= 0) size = kIconSize;
  Dib dib;
  if (!CreateDib(size, &dib)) return nullptr;

  FillBackground(dib.dc, size);
  painter(dib.dc, size, color);

  auto* px = static_cast<unsigned char*>(dib.bits);
  const int count = size * size;
  std::vector<unsigned char> coverage(static_cast<size_t>(count));
  int max_coverage = 1;
  for (int i = 0; i < count; ++i) {
    const int b = px[i * 4 + 0];
    const int g = px[i * 4 + 1];
    const int r = px[i * 4 + 2];
    const int lowest = (std::min)(r, (std::min)(g, b));
    const int a = 255 - lowest;  // 离白底越远越不透明
    coverage[static_cast<size_t>(i)] = static_cast<unsigned char>(a);
    if (a > max_coverage) max_coverage = a;
  }

  // GetRValue 等是宏，不能加 :: 前缀。
  const unsigned char cr = static_cast<unsigned char>(GetRValue(color));
  const unsigned char cg = static_cast<unsigned char>(GetGValue(color));
  const unsigned char cb = static_cast<unsigned char>(GetBValue(color));
  for (int i = 0; i < count; ++i) {
    const int a = coverage[static_cast<size_t>(i)] * 255 / max_coverage;
    px[i * 4 + 0] = cb;
    px[i * 4 + 1] = cg;
    px[i * 4 + 2] = cr;
    px[i * 4 + 3] = static_cast<unsigned char>(a);
  }

  HBITMAP mask = ::CreateBitmap(size, size, 1, 1, nullptr);
  ICONINFO icon_info = {};
  icon_info.fIcon = TRUE;
  icon_info.hbmMask = mask;
  icon_info.hbmColor = dib.bitmap;
  HICON icon = ::CreateIconIndirect(&icon_info);

  if (mask != nullptr) ::DeleteObject(mask);
  ::DeleteObject(dib.bitmap);
  ::DeleteDC(dib.dc);
  return icon;
}

}  // namespace

HICON CreateFocusModeIconSized(int size, bool ascii) {
  return ascii ? RenderGlyphIcon(size, &DrawLatinGlyph, kMuted)
               : RenderGlyphIcon(size, &DrawHanGlyph, kAccent);
}

HICON CreateFocusModeIcon(bool ascii) {
  return CreateFocusModeIconSized(kIconSize, ascii);
}

HICON CreateFocusGearIconSized(int size) {
  return RenderGlyphIcon(size, &DrawGearGlyph, kMuted);
}

HICON CreateFocusGearIcon() { return CreateFocusGearIconSized(kIconSize); }

// ---- LangBarButton --------------------------------------------------------

LangBarButton::LangBarButton(ILangBarSink* sink) : sink_(sink) {}

LangBarButton::~LangBarButton() {
  DropIcon();
  if (bar_sink_ != nullptr) {
    bar_sink_->Release();
    bar_sink_ = nullptr;
  }
}

void LangBarButton::DropIcon() {
  if (icon_ != nullptr) {
    ::DestroyIcon(icon_);
    icon_ = nullptr;
  }
}

void LangBarButton::SetAsciiMode(bool ascii) {
  if (ascii_ == ascii) return;
  ascii_ = ascii;
  DropIcon();  // 图标内容变了（中 ↔ 英）
  NotifyBar(TF_LBI_ICON | TF_LBI_TEXT);
}

void LangBarButton::NotifyBar(DWORD flags) {
  if (bar_sink_ != nullptr) bar_sink_->OnUpdate(flags);
}

HICON LangBarButton::EnsureIcon() {
  if (icon_ == nullptr) icon_ = CreateFocusModeIcon(ascii_);
  return icon_;
}

STDMETHODIMP LangBarButton::QueryInterface(REFIID riid, void** ppv) {
  if (ppv == nullptr) return E_POINTER;
  if (riid == IID_IUnknown || riid == IID_ITfLangBarItem ||
      riid == IID_ITfLangBarItemButton) {
    *ppv = static_cast<ITfLangBarItemButton*>(this);
    AddRef();
    return S_OK;
  }
  // 约束 1：语言栏在 AddItem 里会 QI 这个接口，缺失则 AddItem 返回 E_FAIL。
  if (riid == IID_ITfSource) {
    *ppv = static_cast<ITfSource*>(this);
    AddRef();
    return S_OK;
  }
  *ppv = nullptr;
  return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) LangBarButton::AddRef() {
  return static_cast<ULONG>(::InterlockedIncrement(&ref_));
}

STDMETHODIMP_(ULONG) LangBarButton::Release() {
  const LONG remaining = ::InterlockedDecrement(&ref_);
  if (remaining == 0) delete this;
  return static_cast<ULONG>(remaining);
}

STDMETHODIMP LangBarButton::GetInfo(TF_LANGBARITEMINFO* info) {
  if (info == nullptr) return E_POINTER;
  *info = TF_LANGBARITEMINFO{};
  info->clsidService = kClsidTip;
  info->guidItem = kModeItemGuid;
  info->dwStyle = TF_LBI_STYLE_BTN_BUTTON;
  info->ulSort = 0;
  ::lstrcpynW(info->szDescription, L"中文/英文", 32);
  return S_OK;
}

STDMETHODIMP LangBarButton::GetStatus(DWORD* status) {
  if (status == nullptr) return E_POINTER;
  *status = shown_ ? 0u : TF_LBI_STATUS_HIDDEN;
  return S_OK;
}

STDMETHODIMP LangBarButton::Show(BOOL show) {
  shown_ = (show != FALSE);
  return S_OK;
}

STDMETHODIMP LangBarButton::GetTooltipString(BSTR* text) {
  if (text == nullptr) return E_POINTER;
  const wchar_t* tip = ascii_ ? L"英文模式（点击或按 Shift 切回中文）"
                              : L"中文模式（点击或按 Shift 切到英文）";
  *text = ::SysAllocString(tip);
  return (*text != nullptr) ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP LangBarButton::OnClick(TfLBIClick click, POINT pt,
                                    const RECT* /*rect*/) {
  if (sink_ == nullptr) return S_OK;
  if (click == TF_LBI_CLK_LEFT) {
    sink_->OnLangBarToggleMode();
  } else if (click == TF_LBI_CLK_RIGHT) {
    // 兜底路径。Win11 的输入指示器实测**不**走这里（日志里一次都没有），
    // 走的是 InitMenu；留着是为了兼容仍按老规矩回调的宿主。
    ProbeLog("langbar-right-click", 0);
    sink_->OnLangBarContextMenu(pt);
  }
  return S_OK;
}

STDMETHODIMP LangBarButton::InitMenu(ITfMenu* menu) {
  // 右键菜单在**系统**这一侧渲染：我们只提供条目，点击结果通过
  // OnMenuSelect(id) 回来。这是 TSF 对 BTN_BUTTON 的官方右键路径。
  //
  // 为什么不能在这里自己 TrackPopupMenu：本函数运行在 TSF 的调用栈里，
  // 此时系统正要显示它自己的菜单；再弹一个模态菜单会和它抢焦点。
  if (menu == nullptr) return E_INVALIDARG;
  menu_requested_ = true;
  ProbeLog("langbar-init-menu", 0);

  auto append = [menu](UINT id, const wchar_t* text) {
    menu->AddMenuItem(id, 0, nullptr, nullptr, text,
                      static_cast<ULONG>(::lstrlenW(text) + 1), nullptr);
  };

  append(kMenuCustomizeToolbar, L"自定义工具栏(&T)");
  menu->AddMenuItem(0, MF_SEPARATOR, nullptr, nullptr, nullptr, 0, nullptr);
  append(kMenuSettings, L"设置(&S)");
  append(kMenuQuickTransfer, L"文件快传(&F)");
  append(kMenuAbout, L"关于(&A)");
  append(kMenuHelp, L"帮助与反馈(&H)");
  return S_OK;
}

STDMETHODIMP LangBarButton::OnMenuSelect(UINT id) {
  ProbeLog("langbar-menu-select", id);
  // id == 0 是分隔符/取消，不转发。
  if (id != 0 && sink_ != nullptr) sink_->OnLangBarMenuCommand(id);
  return S_OK;
}

STDMETHODIMP LangBarButton::GetIcon(HICON* icon) {
  if (icon == nullptr) return E_POINTER;
  *icon = EnsureIcon();
  return (*icon != nullptr) ? S_OK : E_FAIL;
}

STDMETHODIMP LangBarButton::GetText(BSTR* text) {
  // 用图标表达，不提供文字（否则任务栏会同时画字和图标）。
  if (text != nullptr) *text = nullptr;
  return S_FALSE;
}

STDMETHODIMP LangBarButton::AdviseSink(REFIID riid, IUnknown* unknown,
                                       DWORD* cookie) {
  if (unknown == nullptr || cookie == nullptr) return E_INVALIDARG;
  if (riid != IID_ITfLangBarItemSink) return kConnectENoConnection;
  if (bar_sink_ != nullptr) return kConnectEAdviselimit;

  ITfLangBarItemSink* sink = nullptr;
  const HRESULT hr =
      unknown->QueryInterface(IID_ITfLangBarItemSink,
                              reinterpret_cast<void**>(&sink));
  if (FAILED(hr) || sink == nullptr) return E_NOINTERFACE;
  bar_sink_ = sink;
  bar_cookie_ = 1;
  *cookie = bar_cookie_;
  return S_OK;
}

STDMETHODIMP LangBarButton::UnadviseSink(DWORD cookie) {
  if (bar_sink_ == nullptr || cookie != bar_cookie_) return kConnectENoConnection;
  bar_sink_->Release();
  bar_sink_ = nullptr;
  bar_cookie_ = 0;
  return S_OK;
}

// ---- LangBarHost ----------------------------------------------------------

LangBarHost::~LangBarHost() { Detach(); }

void LangBarHost::Attach(ITfThreadMgr* thread_mgr, ILangBarSink* sink) {
  Detach();
  if (thread_mgr == nullptr) return;

  ITfLangBarItemMgr* mgr = nullptr;
  const HRESULT hr = thread_mgr->QueryInterface(
      IID_ITfLangBarItemMgr, reinterpret_cast<void**>(&mgr));
  if (FAILED(hr) || mgr == nullptr) {
    ProbeLog("langbar-no-mgr", static_cast<unsigned>(hr), true);
    return;
  }
  mgr_ = mgr;

  item_ = new LangBarButton(sink);
  const HRESULT add = mgr_->AddItem(item_);
  ProbeLog("langbar-add", static_cast<unsigned>(add), FAILED(add));
  if (FAILED(add)) {
    // 加不进去就立刻还原本地状态，避免 Detach 时对未注册对象 RemoveItem。
    item_->Release();
    item_ = nullptr;
  }
}

void LangBarHost::Detach() {
  if (mgr_ != nullptr) {
    if (item_ != nullptr) mgr_->RemoveItem(item_);
    mgr_->Release();
    mgr_ = nullptr;
  }
  if (item_ != nullptr) {
    item_->Release();
    item_ = nullptr;
  }
}

void LangBarHost::SetAsciiMode(bool ascii) {
  if (item_ != nullptr) item_->SetAsciiMode(ascii);
}

}  // namespace focus
