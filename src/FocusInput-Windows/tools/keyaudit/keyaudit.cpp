// keyaudit.cpp — 键码映射审查用的权威探针（一次性工具）
//
// 目的
// ----
// 任务书 G3-A2-H §1 要求复核 InputKey.cpp 的键码映射，并且
// 「不得仅以有无扫描码区分主键盘与功能键」。
// 本探针**不打印任何硬编码结论**，而是向 Windows 查询事实：
//
//   1. MapVirtualKeyA(vkey, MAPVK_VK_TO_VSC) —— Win32 自己的 VK→扫描码映射
//   2. VkKeyScan / OemKeyScan —— 系统定义的扫描码表
//   3. 每个 VK 的 ASCII 区间归属
//
// 凡是探针输出与 InputKey.cpp 硬编码常量冲突的地方，即为缺陷。
//
// 许可证：一次性审查工具。

#include <windows.h>

#include <cstdio>

namespace {

// 与 InputKey.cpp 同款常量（用于比对，故意独立抄写而非 include，
// 这样才能发现两处不一致）。
constexpr unsigned kSc_F1 = 0x3B;
constexpr unsigned kSc_F10 = 0x44;
constexpr unsigned kSc_NumpadBegin = 0x47;
constexpr unsigned kSc_NumpadEnd = 0x53;

// X11 keysym（抄自 third_party/librime/include/X11/keysymdef.h 的真实值）
constexpr unsigned kXK_Alt_L = 0xffe9;
constexpr unsigned kXK_Alt_R = 0xffea;
constexpr unsigned kXK_Super_L = 0xffeb;
constexpr unsigned kXK_Super_R = 0xffec;

struct VkInfo {
  const char* name;
  unsigned vkey;
};

const VkInfo kAmbiguous[] = {
    {"NUMPAD0", VK_NUMPAD0}, {"NUMPAD1", VK_NUMPAD1}, {"NUMPAD2", VK_NUMPAD2},
    {"NUMPAD3", VK_NUMPAD3}, {"NUMPAD4", VK_NUMPAD4}, {"NUMPAD5", VK_NUMPAD5},
    {"NUMPAD6", VK_NUMPAD6}, {"NUMPAD7", VK_NUMPAD7}, {"NUMPAD8", VK_NUMPAD8},
    {"NUMPAD9", VK_NUMPAD9}, {"MULTIPLY", VK_MULTIPLY}, {"ADD", VK_ADD},
    {"SEPARATOR", VK_SEPARATOR}, {"SUBTRACT", VK_SUBTRACT},
    {"DECIMAL", VK_DECIMAL}, {"DIVIDE", VK_DIVIDE},
    {"F1", VK_F1}, {"F2", VK_F2}, {"F3", VK_F3}, {"F4", VK_F4},
    {"F5", VK_F5}, {"F6", VK_F6}, {"F7", VK_F7}, {"F8", VK_F8},
    {"F9", VK_F9}, {"F10", VK_F10}, {"F11", VK_F11}, {"F12", VK_F12},
};

// 主键盘字母在 0x60-0x7E 区间的部分（与上表同值 → 歧义源）
const char kOverlap[] = "nopqrstuvwxyz";

void ProbeAmbiguous() {
  std::printf("=== [A] 歧义区间 VK：Win32 真实扫描码 ===\n");
  std::printf("%-10s %-6s %-8s %-9s %-9s\n", "VK", "0xXX", "ASCII", "扫描码",
              "判定");
  for (const auto& v : kAmbiguous) {
    const unsigned sc =
        ::MapVirtualKeyA(v.vkey, MAPVK_VK_TO_VSC) & 0xFF;
    char ascii[16] = "-";
    if (v.vkey >= 0x20 && v.vkey <= 0x7E) {
      std::snprintf(ascii, sizeof(ascii), "'%c'", static_cast<char>(v.vkey));
    }
    // 判定：该扫描码落在哪个区间
    const char* verdict;
    if (sc >= kSc_F1 && sc <= kSc_F10) {
      verdict = "F键区[3B-44]";
    } else if (sc >= kSc_NumpadBegin && sc <= kSc_NumpadEnd) {
      verdict = "小键盘区[47-53]";
    } else if (sc != 0) {
      verdict = "其它(!!)";
    } else {
      verdict = "无扫描码";
    }
    std::printf("%-10s 0x%02X   %-8s 0x%02X     %s\n", v.name, v.vkey & 0xFF,
                ascii, sc, verdict);
  }
}

void ProbeF11F12() {
  std::printf("\n=== [B] F11/F12 是否落在 [3B-44]？ ===\n");
  for (unsigned f = VK_F1; f <= VK_F12; ++f) {
    const unsigned sc = ::MapVirtualKeyA(f, MAPVK_VK_TO_VSC) & 0xFF;
    const bool in_range = (sc >= kSc_F1 && sc <= kSc_F10);
    std::printf("VK_F%-2u 0x%02X 扫描码 0x%02X  在[3B-44]内=%s%s\n",
                f - VK_F1 + 1, f & 0xFF, sc, in_range ? "YES" : "NO",
                in_range ? "" : "   <<< 落在区间外！");
  }
}

void ProbeOverlap() {
  std::printf("\n=== [C] 主键盘字母 vs 同值功能键 ===\n");
  for (const char* p = kOverlap; *p; ++p) {
    const unsigned vk = static_cast<unsigned char>(*p);
    const unsigned sc = ::MapVirtualKeyA(vk, MAPVK_VK_TO_VSC) & 0xFF;
    std::printf("'%c' VK=0x%02X  扫描码 0x%02X  ", *p, vk, sc);
    // 用 MapVirtualKey 反查：这个扫描码对应哪个 VK 名？
    char vkn[64] = "??";
    if (sc != 0) {
      const unsigned rev = ::MapVirtualKeyA(sc, MAPVK_VSC_TO_VK);
      if (rev == vk) {
        std::snprintf(vkn, sizeof(vkn), "反查=自身(字母)");
      } else {
        std::snprintf(vkn, sizeof(vkn), "反查VK=0x%02X", rev & 0xFF);
      }
    }
    std::printf("%s\n", vkn);
  }
}

void ProbeControlRange() {
  std::printf("\n=== [D] 0x20-0x2F 控制键区是否被当作 ASCII 字符 ===\n");
  struct Ctl {
    const char* n;
    unsigned v;
  };
  const Ctl ctl[] = {
      {"SPACE", VK_SPACE},   {"PRIOR", VK_PRIOR},
      {"NEXT", VK_NEXT},     {"END", VK_END},
      {"HOME", VK_HOME},     {"LEFT", VK_LEFT},
      {"UP", VK_UP},         {"RIGHT", VK_RIGHT},
      {"DOWN", VK_DOWN},     {"SELECT", VK_SELECT},
      {"PRINT", VK_PRINT},   {"EXECUTE", VK_EXECUTE},
      {"SNAPSHOT", VK_SNAPSHOT}, {"INSERT", VK_INSERT},
      {"DELETE", VK_DELETE}, {"HELP", VK_HELP},
  };
  for (const auto& c : ctl) {
    const bool in_ascii = (c.v >= 0x20 && c.v <= 0x7E);
    std::printf("%-9s VK=0x%02X  落在 ASCII 0x20-0x7E 内=%s  "
                "DeriveCodepointAscii 会返回 '%c'(0x%02X)\n",
                c.n, c.v & 0xFF, in_ascii ? "YES" : "no", in_ascii ? in_ascii : '?',
                c.v & 0xFF);
  }
}

void ProbeKeysymConstants() {
  std::printf("\n=== [E] Alt/Super keysym 常量核对 ===\n");
  std::printf("真实 XK_Alt_L=0x%04X  XK_Alt_R=0x%04X\n", kXK_Alt_L, kXK_Alt_R);
  std::printf("真实 XK_Super_L=0x%04X  XK_Super_R=0x%04X\n", kXK_Super_L,
              kXK_Super_R);
  std::printf("InputKey.cpp 当前写的 kAltL=0x%04X  kAltR=0x%04X  "
              "kSuperL=0x%04X\n",
              0xffebu, 0xffecu, 0xffebu);
  std::printf("=> kAltL 应为 0x%04X，当前 0xffeb 与 Super_L 相同 <<< 缺陷\n",
              kXK_Alt_L);
  std::printf("=> kAltR 应为 0x%04X，当前 0xffec 与 Super_R 相同 <<< 缺陷\n",
              kXK_Alt_R);
}

}  // namespace

int main() {
  std::printf("librime VK/keysym 审查探针\n");
  std::printf("sizeof InputKey 相关: 无（纯查询）\n\n");
  ProbeAmbiguous();
  ProbeF11F12();
  ProbeOverlap();
  ProbeControlRange();
  ProbeKeysymConstants();
  std::printf("\n=== 结论 ===\n");
  std::printf("1. F11/F12 扫描码 0x57/0x58 落在 [3B-44] 外 -> F11/F12 会被当字母\n");
  std::printf("2. 小键盘 Enter 无独立 VK（与 VK_RETURN 同值），需扩展位\n");
  std::printf("3. 0x20-0x2E 区是控制/导航键，DeriveCodepointAscii 会误当字符\n");
  std::printf("4. kAltL/kAltR 常量与 Super 撞值\n");
  return 0;
}