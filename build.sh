#!/bin/sh
# Build ./manglish on Linux or macOS. Needs only a C++17 compiler.
# CXX and CXXFLAGS are honoured: CXXFLAGS="-g -fsanitize=address" ./build.sh
set -e
cd "$(dirname "$0")"
export CXX="${CXX:-c++}" CXXFLAGS="${CXXFLAGS:-}"
mkdir -p build
# one compiler process per source file
ls src/*.cpp | xargs -P "$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)" -I{} sh -c \
    '$CXX -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter $CXXFLAGS -pthread -c "$1" -o "build/$(basename "$1" .cpp).o"' sh {}
LIBS="-pthread"
[ "$(uname)" = Linux ] && LIBS="$LIBS -ldl"
$CXX $CXXFLAGS build/*.o -o manglish $LIBS
echo "Built ./manglish"
