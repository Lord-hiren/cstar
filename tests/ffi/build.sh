#!/usr/bin/env bash
# Builds the extern test library: tests/ffi/build.sh [out-dir]
# Writes <out-dir>/libcstest.so (default out-dir: tests/cases/lib/ffi, which
# is git-ignored; the extern cases name it there). CST_TAG=<n> in the
# environment sets what cst_tag() returns; CC picks the compiler (default
# clang). Exit 1 when the library cannot be built.
set -u
here="$(cd "$(dirname "$0")" && pwd)"
out="${1:-$here/../cases/lib/ffi}"
cc="${CC:-clang}"
if ! mkdir -p "$out" ||
   ! "$cc" -std=c11 -O2 -Wall -Wextra -Werror -shared -fPIC \
       -DCST_TAG="${CST_TAG:-0}" -o "$out/libcstest.so" "$here/cstest.c"; then
  echo "tests/ffi/build.sh: cannot build $out/libcstest.so" >&2
  exit 1
fi
