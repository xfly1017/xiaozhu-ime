// ⚠️ 已停用（2026-10-26）：本模块不再参与构建。
//    托盘齿轮图标被「中/英」条目的右键菜单（tsf/FocusMenu.cpp）取代 ——
//    任务栏那个绿色图标是**系统的输入法选择器**，不是我们的设置入口；
//    再加一个托盘图标只会和系统那个重复。
//    文件保留仅作历史参考，不要重新加回 CMakeLists。

// tsf/FocusTray.h — 任务栏托盘图标（「设置」入口）
//
// 为什么设置入口是托盘图标
// ------------------------
// 微信输入法那个绿色齿轮在**通知区域**里，不是语言栏条目。Win8 起语言栏只认
// GUID_LBI_INPUTMODE，第三方塞进去的其他条目会被系统忽略（见 TF_LANGBARITEMINFO
// 文档）。所以「中/英」走 TSF 转换模式隔间（系统画），「设置」走托盘图标。
//
// ⚠️ 必须是**进程级单例**（2026-10-26 实测教训）
// ---------------------------------------------
// 托盘图标在 Shell 里按 (hWnd, uID) 唯一标识 —— 一个窗口一对图标。
// 之前把 FocusTray 当成 FocusTextInputProcessor 的成员，一次 ActivateEx 建一个窗口；
// 而 TSF 会在**同一个线程上反复 ActivateEx**（不是每线程只激活一次），
// 于是 explorer.exe 里堆出了 4 个 FocusTrayWnd → 右下角 4 对重复图标，
// 而且每点一次任务栏就再多一对（NIM_ADD 对已存在的 key 不会失败，会累加）。
//
// 结论（第一性原理）：
//   「图标」是**进程级**资源，「前台进程」也是**进程级**谓词，
//   那么承载它的对象就必须是进程级单例；挂在 per-thread/per-processor 的对象上
//   一定会随激活次数线性增长。
//   反过来，**语言栏条目**是 per-thread 资源（ITfLangBarItemMgr 属于线程），
//   所以 LangBarHost 仍按处理器持有 —— 这两个不能一类看待。
//
// 多进程去重：即使每个进程只有一对图标，微信/Chrome/explorer 各持一份 DLL，
// 也只有「前台窗口所属进程」才挂图标，靠 300ms 定时器自校正。
//
// 已知限制：Win11 会把**新出现的**托盘图标收进「^」溢出区，用户需要在
// 设置 → 个性化 → 任务栏 → 其它系统托盘图标 里勾一次才常驻。这是系统行为，
// 输入法无法绕过。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_TSF_TRAY_H_
#define FOCUS_TSF_TRAY_H_

#include <windows.h>

#include <vector>

namespace focus {

// 托盘菜单命令。
enum TrayCommand : unsigned {
  kTrayOpenConfig = 1,
  kTrayOpenLog = 2,
  kTrayAbout = 3,
};

class ITraySink {
 public:
  virtual ~ITraySink() = default;
  virtual void OnTrayToggleMode() = 0;
  virtual void OnTrayCommand(unsigned command) = 0;
};

class FocusTray {
 public:
  // 进程级唯一实例。故意用 new 且不析构：DLL 卸载时的静态析构顺序不可控，
  // 在 detach 阶段销毁窗口/icons 容易踩 shell 已卸载的坑。
  static FocusTray& Instance();

  FocusTray(const FocusTray&) = delete;
  FocusTray& operator=(const FocusTray&) = delete;

  // 登记一个 TSF 线程的接收者，并在需要时创建唯一的消息窗口。
  // **幂等**：同一线程重复调用只更新 sink，不会多建窗口或多加图标。
  bool Attach(HINSTANCE instance, ITraySink* sink);
  // 注销当前线程。最后一个 sink 消失时才真正销毁窗口与图标。
  void Detach();

  void SetAsciiMode(bool ascii);
  bool alive() const { return hwnd_ != nullptr && ::IsWindow(hwnd_) != FALSE; }

 private:
  FocusTray() = default;
  ~FocusTray();

  static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wparam,
                                  LPARAM lparam);
  LRESULT HandleMessage(UINT msg, WPARAM wparam, LPARAM lparam);

  // 点击托盘时该把命令发给谁：优先「前台窗口所属线程」的处理器。
  ITraySink* ActiveSink();

  void Sync();
  bool AddIcons();
  void RemoveIcons();
  void Destroy();
  void RefreshModeIcon();
  void ShowMenu();
  int IconSize() const;

  // 每个 TSF 线程一条。同一线程重复 ActivateEx 只更新 sink 指针。
  struct SinkEntry {
    DWORD thread_id = 0;
    ITraySink* sink = nullptr;
  };
  std::vector<SinkEntry> sinks_;

  HWND hwnd_ = nullptr;
  bool ascii_ = false;
  bool icons_added_ = false;
  HICON mode_icon_ = nullptr;
  HICON gear_icon_ = nullptr;
};

}  // namespace focus

#endif  // FOCUS_TSF_TRAY_H_
