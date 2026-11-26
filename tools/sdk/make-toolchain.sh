#!/usr/bin/env bash
# tools/sdk/make-toolchain.sh — the Windows SDK's C compiler.
#
# Copies, from a Windows-hosted llvm-mingw tree (the ucrt x86_64 release), only
# what compiling and linking x86-64 C needs, keeping llvm-mingw's layout so
# clang finds its headers and libraries relative to itself:
#   bin/       clang.exe (llvm-mingw's launcher: adds the target options and
#              runs clang-NN.exe), clang-NN.exe, ld.lld.exe, and the DLLs they
#              load (libLLVM-NN, libclang-cpp, libc++, libunwind); config files
#   include/   the MinGW-w64 C headers (not libc++'s)
#   lib/clang/NN/include, lib/clang/NN/lib/windows  clang's own headers and
#              the x86-64 compiler-rt builtins
#   x86_64-w64-mingw32/lib   the CRT and the import libraries (no libc++)
#   LICENSE.TXT and the licence files of the parts above
# Left out: the i686/armv7/aarch64 trees, libc++ and its headers, the bundled
# Python, busybox, lldb, clangd, clang-tidy and the other tools.
#
# Usage: tools/sdk/make-toolchain.sh <llvm-mingw-win dir> <out dir>
set -euo pipefail

src="${1:?usage: make-toolchain.sh <llvm-mingw-win dir> <out dir>}"
out="${2:?usage: make-toolchain.sh <llvm-mingw-win dir> <out dir>}"
if [ ! -f "$src/bin/clang.exe" ] || [ ! -d "$src/x86_64-w64-mingw32/lib" ]; then
  echo "make-toolchain: '$src' is not a Windows-hosted llvm-mingw tree" >&2
  exit 2
fi
ver="$(ls "$src/bin" | sed -n 's/^clang-\([0-9][0-9]*\)\.exe$/\1/p' | head -n 1)"
if [ -z "$ver" ] || [ ! -d "$src/lib/clang/$ver" ]; then
  echo "make-toolchain: cannot find clang-NN.exe and lib/clang/NN in '$src'" >&2
  exit 2
fi

rm -rf "$out"
mkdir -p "$out/bin" "$out/include" "$out/lib/clang/$ver/lib" "$out/x86_64-w64-mingw32"

# The driver, the linker and every DLL they import from the tree.
for f in clang.exe "clang-$ver.exe" ld.lld.exe "libLLVM-$ver.dll" libclang-cpp.dll \
         libc++.dll libunwind.dll; do
  cp -p "$src/bin/$f" "$out/bin/"
done
# clang's per-target config files: x86-64 and the shared MinGW one.
for f in "$src"/bin/x86_64-*.cfg "$src"/bin/mingw32-common.cfg; do
  [ -e "$f" ] && cp -p "$f" "$out/bin/"
done

# The C headers; libc++'s live under include/c++ and are not needed for C.
(cd "$src/include" && tar cf - --exclude=./c++ .) | (cd "$out/include" && tar xf -)

# clang's resource directory: its headers, and the x86-64 Windows builtins.
cp -rp "$src/lib/clang/$ver/include" "$out/lib/clang/$ver/"
if [ -d "$src/lib/clang/$ver/lib/windows" ]; then
  mkdir -p "$out/lib/clang/$ver/lib/windows"
  for f in "$src/lib/clang/$ver/lib/windows"/libclang_rt.builtins-x86_64.a; do
    [ -e "$f" ] && cp -p "$f" "$out/lib/clang/$ver/lib/windows/"
  done
fi

# The x86-64 CRT and import libraries, without libc++.
cp -rp "$src/x86_64-w64-mingw32/lib" "$out/x86_64-w64-mingw32/"
find "$out/x86_64-w64-mingw32/lib" -name 'libc++*' -delete

# Licences.
cp -p "$src/LICENSE.TXT" "$out/"
for d in "$src"/share/doc "$src"/licenses; do
  [ -d "$d" ] && { mkdir -p "$out/licenses"; cp -rp "$d"/. "$out/licenses/"; }
done
exit 0
