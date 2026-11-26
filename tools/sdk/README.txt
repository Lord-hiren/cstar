cstar for Windows (preview)
===========================

This folder is a complete cstar toolchain for Windows 10 and 11 (x64).
Nothing else needs to be installed.

  bin\cstar.exe            the cstar command
  toolchain\               the C compiler cstar uses: llvm-mingw's clang,
                           trimmed to x86-64 C. cstar.exe finds it by itself.
  LICENSE.txt              cstar's licence (MIT)
  toolchain\LICENSE.TXT    the compiler's licences (LLVM: Apache-2.0 with the
                           LLVM exception; MinGW-w64: permissive licences)

Using it
--------

  bin\cstar.exe run hello.cst      compile (cached) and run
  bin\cstar.exe build hello.cst    write hello.exe
  bin\cstar.exe check hello.cst    check the program without compiling
  bin\cstar.exe --help             all commands

To type just "cstar", add this folder's "bin" to your PATH.

The first program you run compiles cstar's runtime for your CPU, which takes a
second or two. After that, a new program takes a fraction of a second, and one
you ran before starts at once. Compiled programs are cached in
%LOCALAPPDATA%\cstar.

Documentation and source: https://github.com/Lord-hiren/cstar
