#!/usr/bin/env bash
# 在 Linux 交叉編譯 Windows exe（需要 mingw-w64）
set -e
cd "$(dirname "$0")/.."
cmake --preset cross-mingw
cmake --build --preset cross-mingw -j
echo "完成: build/cross-mingw/games/sample/sample.exe"
