# FocusInput-Windows — 顶层构建配置
#
# 许可证边界：本文件及 src/ 下全部代码为专注输入法自有版权，可闭源商业分发。
# 引入的第三方组件清单与义务见 licenses/LICENSE_AUDIT.md 与 docs/LICENSE_AUDIT.md。

cmake_minimum_required(VERSION 3.24)
project(FocusInputWindows VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  set(FOCUS_ARCH "x64")
elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
  set(FOCUS_ARCH "x86")
else()
  message(FATAL_ERROR "Unsupported pointer size: ${CMAKE_SIZEOF_VOID_P}")
endif()

option(FOCUS_BUILD_TSF      "构建 TSF 前端（CI 中可不开启以降低依赖）" ON)
option(FOCUS_BUILD_ENGINE   "构建输入引擎适配器与自检程序"                ON)
option(FOCUS_BUILD_TESTS    "构建单元测试"                                   ON)
option(FOCUS_ENABLE_LOGGING "构建带日志的 Release 版本"                      OFF)
option(FOCUS_ENABLE_MATURE_CORE "Use the mature engine Windows integration" ON)
option(FOCUS_MATURE_SEPARATE_PROFILE "Register mature engine with separate test identity" OFF)
option(FOCUS_TEST_NO_SHOW "L1 假宿主验证：让候选窗永不真正显示（禁止 ShowWindow）" OFF)
if(FOCUS_TEST_NO_SHOW)
  # 只影响 ui/CandidateWindow.cpp 的 Show()：状态照常推进，Win32 显示调用全部跳过。
  # 生产构建与安装包都不带这个宏（默认 OFF）。
  add_compile_definitions(FOCUS_TEST_NO_SHOW=1)
  message(STATUS "FOCUS_TEST_NO_SHOW=ON：候选窗不会真正显示（仅用于自动化验证）")
endif()
if(FOCUS_ENABLE_MATURE_CORE AND FOCUS_MATURE_SEPARATE_PROFILE)
  add_compile_definitions(FOCUS_MATURE_TEST_IDENTITY=1)
endif()
set(FOCUS_CORE_ROOT "${CMAKE_SOURCE_DIR}/../FocusInput-Core" CACHE PATH
    "Independent FocusInput-Core checkout")

# 隐私红线：本工程日志不得包含用户输入文本。编译期强制，避免后续有人加错。
if(FOCUS_ENABLE_LOGGING)
  add_compile_definitions(FOCUS_ENABLE_LOGGING=1)
else()
  add_compile_definitions(FOCUS_ENABLE_LOGGING=0)
endif()

if(MSVC)
  # ⚠️ 不要加 /permissive-。
  #    实测：在 CMAKE_CXX_STANDARD=17（CMake 生成 /std:c++17）的同时加 /permissive-，
  #    MSVC 19.44 会在 <yvals_core.h> + <type_traits> 的包含顺序上出错，
  #    报 xsmf_control.h(48) `conditional_t` 未定义 —— 波及所有包含 <windows.h> 的 TU，
  #    与是否链接 librime 无关。
  add_compile_options(/W4 /Zc:__cplusplus /utf-8 /EHsc /MP)
  # /MT 下 MSVC 头文件顺序缺陷的强制修复，见 src/common/msvc_pch.h 注释。
  # 不加会导致所有包含 <windows.h> 的 TU 报 conditional_t 未定义。
  add_compile_options(/FI "${CMAKE_SOURCE_DIR}/src/common/msvc_pch.h")
  # C4267/C4244：librime 的整型宽度转换属于已知噪声，不在此处放宽全局等级。
  add_compile_options(/wd4267 /wd4244)

  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
  add_compile_options(-Wall -Wextra)
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

# ---------------------------------------------------------------------------
# 正式版使用共享 Core 和动态成熟内核。
# ---------------------------------------------------------------------------

add_subdirectory(src/common)

# ⚠️ 顺序要求（依赖方向）：
#     input → engine → ui
#   focus_input 是**唯一**的键码转换入口，focus_engine 依赖它。
#   放在 engine 之后会CMake 报 target 不存在。
add_subdirectory(src/input)

if(FOCUS_BUILD_ENGINE)
  if(NOT EXISTS "${FOCUS_CORE_ROOT}/CMakeLists.txt")
    message(FATAL_ERROR "FocusInput-Core checkout missing: ${FOCUS_CORE_ROOT}")
  endif()
  set(FOCUS_CORE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  add_subdirectory("${FOCUS_CORE_ROOT}" "${CMAKE_BINARY_DIR}/shared-core")
  add_subdirectory(src/config)
  add_subdirectory(src/dictionary)
  add_subdirectory(src/engine)
endif()

# 诊断与注册工具
add_subdirectory(tools)

if(FOCUS_BUILD_TSF)
  add_subdirectory(src/ui)
  add_subdirectory(src/tsf)
endif()

if(FOCUS_BUILD_TESTS)
  enable_testing()
  # 暴露真实/桩模式给 tests（真实集成测试只在 REAL 模式编译）
  add_subdirectory(tests)
endif()

message(STATUS "============================================")
message(STATUS " FocusInput-Windows ${PROJECT_VERSION}")
message(STATUS "  arch            : ${FOCUS_ARCH}")
message(STATUS "  TSF frontend    : ${FOCUS_BUILD_TSF}")
message(STATUS "  engine adapter  : ${FOCUS_BUILD_ENGINE}")
message(STATUS "  logging enabled : ${FOCUS_ENABLE_LOGGING}")
message(STATUS "============================================")
