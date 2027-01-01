#!/bin/sh
# Build ./manglish on Linux or macOS. Needs only a C++17 compiler.
set -e
cd "$(dirname "$0")"
CXX=${CXX:-c++}
mkdir -p build
# one compiler process per source file
ls src/*.cpp | xargs -P "$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)" -I{} sh -c \
    '"$0" -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -pthread -c "$1" -o "build/$(basename "$1" .cpp).o"' "$CXX" {}
LIBS="-pthread"
[ "$(uname)" = Linux ] && LIBS="$LIBS -ldl"
$CXX build/*.o -o manglish $LIBS
echo "Built ./manglish"
