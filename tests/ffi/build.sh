#!/usr/bin/env bash
# Builds the extern test library: tests/ffi/build.sh [--dll] [out-dir]
# Writes <out-dir>/libcstest.so, or with --dll <out-dir>/cstest.dll (default
# out-dir: tests/cases/lib/ffi, which is git-ignored; the extern cases name
# it there). CST_TAG=<n> in the environment sets what cst_tag() returns; CC
# picks the compiler (default clang; for --dll a Windows-targeting clang, such
# as the SDK's toolchain/bin/clang.exe). A compiler that is a Windows program
# (CC ends in .exe) gets its paths in Windows form, from WSL (wslpath) or Git
# Bash (cygpath). Exit 1 when the library cannot be built.
set -u
dll=""
if [ "${1:-}" = --dll ]; then
  dll=1
  shift
fi
here="$(cd "$(dirname "$0")" && pwd)"
out="${1:-$here/../cases/lib/ffi}"
cc="${CC:-clang}"
if [ -n "$dll" ]; then
  name=cstest.dll
  flags=(-shared)
else
  name=libcstest.so
  flags=(-shared -fPIC)
fi
src="$here/cstest.c"
dst="$out/$name"
if ! mkdir -p "$out"; then
  echo "tests/ffi/build.sh: cannot create $out" >&2
  exit 1
fi
case "$cc" in
  *.exe | *.EXE)
    if command -v wslpath >/dev/null 2>&1; then
      src="$(wslpath -w "$src")"
      dst="$(wslpath -w "$(cd "$out" && pwd)")\\$name"
    elif command -v cygpath >/dev/null 2>&1; then
      src="$(cygpath -w "$src")"
      dst="$(cygpath -w "$(cd "$out" && pwd)")\\$name"
    fi ;;
esac
if ! "$cc" -std=c11 -O2 -Wall -Wextra -Werror "${flags[@]}" \
       -DCST_TAG="${CST_TAG:-0}" -o "$dst" "$src"; then
  echo "tests/ffi/build.sh: cannot build $out/$name" >&2
  exit 1
fi
