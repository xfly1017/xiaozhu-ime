// tsf/FocusLangBar.h — 任务栏「中/英」条目（TSF 语言栏）
//
// 为什么是语言栏而不是自绘浮窗
// ----------------------------
// 用户对照微信输入法：那个「中」在**系统任务栏**的输入法指示区，不是浮动小窗。
// 微信/搜狗/微软拼音走的都是 TSF 的 ITfLangBarItemButton。
//
// 三个硬约束（都是踩出来的，改动前先读）
// --------------------------------------
// 1) 条目对象**必须同时实现 ITfSource**。语言栏在 AddItem 里会
//    QueryInterface(IID_ITfSource) 然后 AdviseSink(IID_ITfLangBarItemSink)。
//    只实现 ITfLangBarItemButton → AddItem 直接返回 E_FAIL（0x80004005），
//    而且系统在抛错前已经调过 GetInfo，很容易误判成「参数不合法」。
//
// 2) Win8 起只认 GUID_LBI_INPUTMODE。其他 GUID 的条目会被系统**忽略**
//    （TF_LANGBARITEMINFO 文档原文）。所以这里只放一个条目：
//    「中/英」= GUID_LBI_INPUTMODE。
//
// 3) 由此推论：这条路径只产出「中/英」一个条目。
//    任务栏上另一个图标（微信那个绿色方块）**不是**语言栏条目，而是
//    **系统输入指示器** —— 它画的是语言档案里 `IconFile` / `IconIndex`
//    指向的图标（2026-10-26 实测微信输入法：IconFile = wetype_tip.dll）。
//    档案里没有 IconFile 时，系统只能退回去画语言简称，于是显示「简体」。
//    注册侧怎么补见 tools/focus-register（RegisterProfile 传入 icon）。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_TSF_LANG_BAR_H_
#define FOCUS_TSF_LANG_BAR_H_

#include <windows.h>

#include <msctf.h>

#include <ctfutb.h>

namespace focus {

// 图标工厂：语言栏条目与托盘共用，避免两处各画一套。
// 返回的 HICON 由调用方 DestroyIcon。
HICON CreateFocusModeIcon(bool ascii);
HICON CreateFocusGearIcon();
// 托盘用系统小图标尺寸（SM_CXSMICON，通常 16px），比缩放大图更清晰。
HICON CreateFocusModeIconSized(int size, bool ascii);
HICON CreateFocusGearIconSized(int size);

// 按钮回调（宿主实现）。
class ILangBarSink {
 public:
  virtual ~ILangBarSink() = default;
  // 左键点击「中/英」。
  virtual void OnLangBarToggleMode() = 0;
  // 右键点击「中/英」。pt 为屏幕坐标（TSF 传入）。
  // 仅作兜底：Win11 的输入指示器不走 OnClick(CLK_RIGHT)，走 InitMenu。
  virtual void OnLangBarContextMenu(POINT screen_point) = 0;
  // 用户在系统画的右键菜单里点了某一项（id 见 tsf/FocusMenu.h）。
  virtual void OnLangBarMenuCommand(unsigned id) = 0;
};

// 「中/英」条目。
class LangBarButton : public ITfLangBarItemButton, public ITfSource {
 public:
  explicit LangBarButton(ILangBarSink* sink);

  // ---- IUnknown ----
  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
  STDMETHODIMP_(ULONG) AddRef() override;
  STDMETHODIMP_(ULONG) Release() override;

  // ---- ITfLangBarItem ----
  STDMETHODIMP GetInfo(TF_LANGBARITEMINFO* info) override;
  STDMETHODIMP GetStatus(DWORD* status) override;
  STDMETHODIMP Show(BOOL show) override;
  STDMETHODIMP GetTooltipString(BSTR* text) override;

  // ---- ITfLangBarItemButton ----
  STDMETHODIMP OnClick(TfLBIClick click, POINT pt, const RECT* rect) override;
  STDMETHODIMP InitMenu(ITfMenu* menu) override;
  STDMETHODIMP OnMenuSelect(UINT id) override;
  STDMETHODIMP GetIcon(HICON* icon) override;
  STDMETHODIMP GetText(BSTR* text) override;

  // ---- ITfSource（约束 1，缺了 AddItem 必失败）----
  STDMETHODIMP AdviseSink(REFIID riid, IUnknown* unknown,
                          DWORD* cookie) override;
  STDMETHODIMP UnadviseSink(DWORD cookie) override;

  void SetAsciiMode(bool ascii);
  bool ascii_mode() const { return ascii_; }
  // 是否已有人调过 InitMenu（用于诊断系统走的是哪条右键路径）。
  bool menu_requested() const { return menu_requested_; }

 private:
  ~LangBarButton();

  HICON EnsureIcon();
  void DropIcon();
  void NotifyBar(DWORD flags);

  ILangBarSink* sink_ = nullptr;
  LONG ref_ = 1;
  bool ascii_ = false;
  bool shown_ = true;
  HICON icon_ = nullptr;
  // 语言栏装的 sink：状态变化时用它通知系统重画。
  ITfLangBarItemSink* bar_sink_ = nullptr;
  DWORD bar_cookie_ = 0;
  bool menu_requested_ = false;
};

// 条目的生命周期（挂在 TIP 的 Activate / Deactivate 上）。
//
// 每个宿主进程都会 AddItem 一份，但语言栏只为**当前活动 TIP** 画条目，
// 所以不需要像浮窗那样做「只让前台进程显示」的去重。
class LangBarHost {
 public:
  LangBarHost() = default;
  ~LangBarHost();

  LangBarHost(const LangBarHost&) = delete;
  LangBarHost& operator=(const LangBarHost&) = delete;

  void Attach(ITfThreadMgr* thread_mgr, ILangBarSink* sink);
  void Detach();
  bool attached() const { return mgr_ != nullptr; }

  void SetAsciiMode(bool ascii);

 private:
  ITfLangBarItemMgr* mgr_ = nullptr;
  LangBarButton* item_ = nullptr;
};

}  // namespace focus

#endif  // FOCUS_TSF_LANG_BAR_H_
