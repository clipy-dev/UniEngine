#!/bin/sh
# 用系統 g++ + Mesa 編出無頭測試版（Linux 開發 / CI 用）
#   tests/headless/build.sh [遊戲] [輸出]
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
GAME="${1:-sample}"
OUT="${2:-$ROOT/.uni/headless/$GAME}"
OBJ="$ROOT/.uni/headless/obj"
mkdir -p "$OBJ" "$(dirname "$OUT")"
INC="-I$ROOT/engine -I$ROOT/third_party/stb -I$ROOT/third_party/box2d/include"
CXXFLAGS="-std=c++20 -O1 -g -Wall -Wextra -Wno-missing-field-initializers -DUNI_HEADLESS $INC"
objs=""
compile() { # $1 src $2 lang
  o="$OBJ/$(echo "$1" | sed "s|$ROOT/||; s|/|_|g").o"
  if [ ! -f "$o" ] || [ "$1" -nt "$o" ] || [ -n "$(find "$ROOT/engine" -name '*.h' -newer "$o" | head -1)" ]; then
    if [ "$2" = c ]; then cc -std=gnu17 -O2 -w -ffp-contract=off $INC -I$ROOT/third_party/box2d/src -c "$1" -o "$o"
    else c++ $CXXFLAGS -c "$1" -o "$o"; fi
  fi
  objs="$objs $o"
}
for f in $(find "$ROOT/engine/uni" -name '*.cpp' -not -path '*/platform/win/*' -not -path '*/platform/android/*'); do compile "$f" cpp; done
for f in $(find "$ROOT/games/$GAME/src" -name '*.cpp'); do compile "$f" cpp; done
compile "$ROOT/third_party/stb_impl.c" c
for f in "$ROOT"/third_party/box2d/src/*.c; do compile "$f" c; done
c++ $objs -o "$OUT" -lEGL -lGLESv2 -lpthread -lm
echo "$OUT"
