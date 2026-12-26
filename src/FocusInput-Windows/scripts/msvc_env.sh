#!/usr/bin/env bash
# scripts/msvc_env.sh — 在 Git Bash / 类 Unix shell 中构造 MSVC + Windows SDK 环境
#
# 用法：
#   source scripts/msvc_env.sh
#   cmake -S . -B build ...
#
# 为什么需要它：
#   VS 的「Visual Studio 17 2022」生成器在非标准 shell 环境下探测编译器会失败
#   （报 "The CXX compiler identification is unknown"），而用 Ninja 生成器 +
#   显式 INCLUDE/LIB/PATH 可以稳定工作。
#
# 版本路径集中在此文件维护。升级 VS 或 SDK 后只改这里。

set -o pipefail

# --- 可配置区（按本机实际情况填写）---
FOCUS_VS_ROOT="${FOCUS_VS_ROOT:-/d/dev/VS2022}"
FOCUS_MSVC_VER="${FOCUS_MSVC_VER:-14.44.35207}"
FOCUS_SDK_VER="${FOCUS_SDK_VER:-10.0.26100.0}"
# ------------------------------------

_focus_win_sdk="/c/Program Files (x86)/Windows Kits/10"
_focus_msvc_dir="${FOCUS_VS_ROOT}/VC/Tools/MSVC/${FOCUS_MSVC_VER}"

if [ ! -d "${_focus_msvc_dir}" ]; then
  echo "msvc_env: 找不到 MSVC 工具链：${_focus_msvc_dir}" >&2
  echo "           请检查 FOCUS_MSVC_VER（当前 ${FOCUS_MSVC_VER}）" >&2
  return 1 2>/dev/null || exit 1
fi

if [ ! -d "${_focus_win_sdk}/Include/${FOCUS_SDK_VER}" ]; then
  echo "msvc_env: 找不到 Windows SDK ${FOCUS_SDK_VER}" >&2
  echo "         可用版本：$(ls "${_focus_win_sdk}/Include" 2>/dev/null | tr '\n' ' ')" >&2
  return 1 2>/dev/null || exit 1
fi

# Windows 侧路径需反斜杠形式，供 MSVC 自身读取
_winpath() { echo "$1" | sed -e 's|^/c/|C:/|' -e 's|^/d/|D:/|' -e 's|/|\\|g'; }

export INCLUDE="$(_winpath "${_focus_msvc_dir}/include");$(_winpath "${_focus_win_sdk}/Include/${FOCUS_SDK_VER}/ucrt");$(_winpath "${_focus_win_sdk}/Include/${FOCUS_SDK_VER}/um");$(_winpath "${_focus_win_sdk}/Include/${FOCUS_SDK_VER}/shared");$(_winpath "${_focus_win_sdk}/Include/${FOCUS_SDK_VER}/winrt");$(_winpath "${_focus_win_sdk}/Include/${FOCUS_SDK_VER}/cppwinrt")"

export LIB="$(_winpath "${_focus_msvc_dir}/lib/x64");$(_winpath "${_focus_win_sdk}/Lib/${FOCUS_SDK_VER}/ucrt/x64");$(_winpath "${_focus_win_sdk}/Lib/${FOCUS_SDK_VER}/um/x64")"

export LIBPATH="$LIB"

export PATH="${_focus_msvc_dir}/bin/Hostx64/x64:${_focus_win_sdk}/bin/${FOCUS_SDK_VER}/x64:${PATH}"

# CMake / Ninja 位置（VS 自带，避免依赖系统安装）
export FOCUS_CMAKE="${FOCUS_VS_ROOT}/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
export FOCUS_NINJA="${FOCUS_VS_ROOT}/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe"
export FOCUS_CL="${_focus_msvc_dir}/bin/Hostx64/x64/cl.exe"

unset _focus_win_sdk _focus_msvc_dir _winpath

if [ "${FOCUS_VERBOSE:-0}" = "1" ]; then
  echo "msvc_env: MSVC ${FOCUS_MSVC_VER} @ ${FOCUS_VS_ROOT}" >&2
  echo "msvc_env: SDK  ${FOCUS_SDK_VER}" >&2
fi