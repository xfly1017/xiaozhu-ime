// tsf/FocusMenu.h — 「中/英」条目的右键菜单（设置入口）
//
// 为什么菜单挂在「中/英」上而不是单独一个齿轮图标
// ------------------------------------------------
// 用户对照微信输入法澄清过：任务栏那块绿色图标是**系统的输入法选择器**
// （点开列出所有输入法，可切换），系统自己管理；微信输入法自己的图标只有
// 一个「中」，左键切中英、右键弹菜单。
//
// 我们照同一个结构：
//   系统输入指示器 → 由语言档案的 IconFile 提供图标（见 focus-register）
//   「中/英」条目   → 本文件所在模块负责它的右键菜单
// 所以不再需要额外的托盘图标；多一个图标反而和系统那个重复。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_TSF_MENU_H_
#define FOCUS_TSF_MENU_H_

#include <windows.h>

namespace focus {

// 右键菜单命令。数值即菜单项 id，返回 0 表示用户取消了。
enum MenuCommand : unsigned {
  kMenuCustomizeToolbar = 1,
  kMenuSettings = 2,
  kMenuAbout = 3,
  kMenuHelp = 4,
  kMenuQuickTransfer = 5,
};

// 在屏幕坐标处弹出菜单，阻塞到用户选择或取消，返回 MenuCommand。
//
// 阻塞是刻意的：菜单的焦点/点外收起都由系统负责，比自己画浮层可靠得多。
// 调用方（TSF 语言栏点击）本来就处在一次用户交互里，阻塞期间没有其他键要处理。
unsigned ShowFocusContextMenu(POINT screen_point);

}  // namespace focus

#endif  // FOCUS_TSF_MENU_H_
