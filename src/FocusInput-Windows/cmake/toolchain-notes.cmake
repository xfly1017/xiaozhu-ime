# FocusInput-Windows — MSVC x64 构建引导
#
# 用法（在 Git Bash / 普通 shell 中）：
#   source scripts/msvc_env.sh
#   cmake -S . -B build -G "Visual Studio 17 2022" -A x64
#   cmake --build build --config Release
#
# 或直接用 scripts/build.sh（自动完成上述全过程）。

if(MSVC)
  set(FOCUS_MSVC_TOOLSET "v143" CACHE STRING "MSVC 工具集")
  add_compile_definitions(_WIN32_WINNT=0x0A00 WINVER=0x0A00 NOMINMAX)
endif()

# TSF 前端需要 msimg32.lib / user32.lib / ole32.lib 等，
# 由 src/tsf/CMakeLists.txt 显式链接，不在此处全局污染。

# 禁止环境变量注入 librime 插件（见 docs/LICENSE_AUDIT.md 风险 R3）。
# 插件列表由 file(GLOB) 决定，RIME_PLUGINS 会改写它并可能引入 GPL 组件。
if(DEFINED ENV{RIME_PLUGINS})
  message(WARNING "检测到 RIME_PLUGINS 环境变量，构建前请清除它。"
                  "（docs/LICENSE_AUDIT.md 风险 R3）")
endif()