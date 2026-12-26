#!/usr/bin/env bash
# scripts/build.sh — 可复现构建入口
#
# 用法：
#   scripts/build.sh                 # 桩模式（无 librime），用于开发 TSF/UI
#   scripts/build.sh --with-rime     # 含 librime 完整构建（G3 前置）
#   scripts/build.sh --debug         # Debug 配置
#   scripts/build.sh --clean         # 先清理 build 目录
#   scripts/build.sh --test          # 构建后运行单元测试
#
# 退出码非 0 表示构建或测试失败。

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(dirname "$SCRIPT_DIR")"

BUILD_DIR="$ROOT/build"
BUILD_TYPE="Release"
WITH_RIME=0
RUN_TEST=0
CLEAN=0

for arg in "$@"; do
  case "$arg" in
    --with-rime) WITH_RIME=1 ;;
    --debug)     BUILD_TYPE="Debug" ;;
    --clean)     CLEAN=1 ;;
    --test)      RUN_TEST=1 ;;
    -h|--help)   sed -n '2,12p' "$0"; exit 0 ;;
    *) echo "未知参数: $arg（用 --help 查看用法）" >&2; exit 2 ;;
  esac
done

# shellcheck source=scripts/msvc_env.sh
source "$SCRIPT_DIR/msvc_env.sh"

if [ ! -x "$FOCUS_CMAKE" ] && [ ! -f "$FOCUS_CMAKE" ]; then
  echo "错误：找不到 CMake。请检查 FOCUS_VS_ROOT（当前 $FOCUS_VS_ROOT）" >&2
  exit 1
fi

if [ "$CLEAN" = "1" ]; then
  echo ">>> 清理 $BUILD_DIR"
  rm -rf "$BUILD_DIR"
fi

CMAKE_ARGS=(
  -S "$ROOT"
  -B "$BUILD_DIR"
  -G Ninja
  -DCMAKE_MAKE_PROGRAM="$FOCUS_NINJA"
  -DCMAKE_CXX_COMPILER="$FOCUS_CL"
  -DCMAKE_BUILD_TYPE="$BUILD_TYPE"
)

if [ "$WITH_RIME" = "1" ]; then
  # 真实模式需要 librime 已构建。缺失时给出明确的修复步骤，而不是静默降级成桩。
  RIME_LIB="$ROOT/third_party/librime/build-rime/rime.dll"
  if [ ! -f "$RIME_LIB" ]; then
    cat >&2 <<EOF
错误：--with-rime 需要已构建的 librime，但未找到：
  $RIME_LIB

请依次运行：
  bash scripts/fetch-rime.sh          # 拉取 librime 1.17.0 + submodule
  bash scripts/fetch-boost.sh         # Boost 源码树（librime 只用 header-only regex）
  export BOOST_ROOT=<脚本输出>
  bash scripts/build-rime-deps.sh     # 构建 glog/leveldb/yaml-cpp/marisa/opencc
  bash scripts/build-librime.sh       # 构建 rime.dll

**不会静默回退到桩模式** —— 桩模式不构成 G3 验收通过。
EOF
    exit 1
  fi
  CMAKE_ARGS+=(-DFOCUS_RIME_FETCH=OFF -DFOCUS_RIME_REQUIRED=ON)
else
  CMAKE_ARGS+=(-DFOCUS_RIME_FETCH=OFF)
fi

echo ">>> 配置（$BUILD_TYPE，rime=$WITH_RIME）"
"$FOCUS_CMAKE" "${CMAKE_ARGS[@]}"

echo ">>> 编译"
"$FOCUS_CMAKE" --build "$BUILD_DIR"

echo
echo ">>> 产物"
ls -la "$BUILD_DIR/bin" 2>/dev/null || true

if [ "$RUN_TEST" = "1" ]; then
  echo
  echo ">>> 单元测试"
  "$BUILD_DIR/bin/focus_tests.exe"
  rc=$?
  if [ $rc -ne 0 ]; then
    echo "单元测试失败（退出码 $rc）" >&2
    exit $rc
  fi
fi

echo
echo ">>> 完成"
if [ "$WITH_RIME" != "1" ]; then
  echo "注意：本次为**桩模式**，引擎无真实候选能力。G3 前必须用 --with-rime 重建。"
fi
echo "注意：本流程**未执行任何输入法注册**。注册需明确许可后在 G2 单独进行。"