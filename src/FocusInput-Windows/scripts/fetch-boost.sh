#!/usr/bin/env bash
# scripts/fetch-boost.sh — 获取 Boost 源码树（librime 硬依赖）
#
# librime 只用 Boost.Regex（header-only），但 CMake 的 find_package(Boost)
# 要求存在完整的 boost/ 头文件树。
#
# 用法：
#   bash scripts/fetch-boost.sh              # 下载并解压到 .deps/
#   bash scripts/fetch-boost.sh --version 1.87.0
#
# 注意：
#   - Boost 官方只提供 .7z 与 .tar.gz；本脚本用 .tar.gz（tar 可直接解压，
#     不需要 7-Zip）。**不修改** Boost 原始内容，也不运行 bootstrap/b2
#     （因为只需头文件）。
#   - 许可证：BSL-1.0，见 <root>/boost_1_xx_0/LICENSE_1_0.txt

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(dirname "$SCRIPT_DIR")"
DEPS="$ROOT/.deps"

VERSION="${FOCUS_BOOST_VERSION:-1.87.0}"
# 1.87.0 → boost_1_87_0
UNDERSCORE="${VERSION//./_}"
TARBALL="boost_${UNDERSCORE}"
DIR="$DEPS/$TARBALL"

if [ -f "$DIR/boost/version.hpp" ]; then
  echo ">>> Boost 已就绪：$DIR"
  grep "define BOOST_LIB_VERSION" "$DIR/boost/version.hpp"
  echo "export BOOST_ROOT=\"$DIR\""
  exit 0
fi

mkdir -p "$DEPS"
cd "$DEPS"

URL="https://archives.boost.io/release/${VERSION}/source/boost_${UNDERSCORE}.tar.gz"
echo ">>> 下载 Boost $VERSION"
echo "    $URL"
curl -sL --max-time 900 -o boost.tar.gz "$URL"

SIZE=$(stat -c%s boost.tar.gz)
if [ "$SIZE" -lt 1000000 ]; then
  echo "错误：下载内容异常（${SIZE} 字节），可能是 404 或代理拦截：" >&2
  head -c 200 boost.tar.gz >&2
  echo >&2
  exit 1
fi
echo "    大小 ${SIZE} 字节"

echo ">>> 解压"
tar xzf boost.tar.gz
rm -f boost.tar.gz

if [ ! -f "$DIR/boost/version.hpp" ]; then
  echo "错误：解压后未找到 $DIR/boost/version.hpp" >&2
  exit 1
fi

echo ">>> 完成"
grep "define BOOST_LIB_VERSION" "$DIR/boost/version.hpp"
cat <<EOF

下一步：
  export BOOST_ROOT="$DIR"
  bash scripts/build-rime-deps.sh
  bash scripts/build-librime.sh
EOF