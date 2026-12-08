#!/bin/sh
# Builds and runs the NSIM unit tests (Linux, g++ 13+). Needs ../../lz4src (github.com/lz4/lz4) and nifly test meshes.
set -e
cd "$(dirname "$0")"
LZ=../../lz4src/lib
g++ -std=c++23 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -I.. -I$LZ \
  tests.cpp ../Text.cpp ../Nif.cpp ../Dds.cpp ../Bsa.cpp ../Mo2.cpp ../Files.cpp ../Physics.cpp ../Analyze.cpp ../Report.cpp \
  -x c $LZ/lz4.c $LZ/lz4hc.c $LZ/lz4frame.c $LZ/xxhash.c -o /tmp/nsim_tests
/tmp/nsim_tests "${1:-../../nifly/tests/input}"
