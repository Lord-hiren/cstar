# cstar — build system.
# Produces build/cstar (CLI driver + frontend + codegen) with the embedded
# runtime sources (build/runtime_embed.h, generated from runtime/cstar_rt.*),
# plus build/pentest, a legacy alias of the same driver (kept until v0.4).

CXX = clang++
CC = clang
CXXFLAGS = -std=c++17 -Wall -Wextra -O2 -Isrc -Ibuild

# The runtime TU is precompiled at build time with exactly the flags the
# driver uses for its on-demand path, then embedded in `build/cstar`.
# A first-ever `run`/`build` links against that object instead of spending
# ~6 s compiling 8k lines of C (TODO.txt cold-start speed goal). The
# build machine's CPU fingerprint (build/cpufp: the cpuid feature flags) is
# embedded as well: the driver only uses the object when the host reports
# the same fingerprint, and otherwise falls back to compiling + caching it.
RT_CFLAGS = -std=c11 -O3 -march=native
# The runtime sources embedded in every driver. cstar_rt_win.c is the
# runtime's Windows layer: cstar_rt.c includes it only when _WIN32 is set.
RT_SRC = runtime/cstar_rt.c runtime/cstar_rt.h runtime/cstar_rt_win.c
RT_OBJ = build/cstar_rt.o
RT_CPU = build/cstar_rt.cpu

SRC = src/main.cpp src/lexer.cpp src/parser.cpp src/semantic.cpp \
      src/diagnostics.cpp src/codegen.cpp src/modules.cpp \
      src/platform_posix.cpp src/sha256.cpp src/cpu_fingerprint.cpp
OBJ = $(patsubst src/%.cpp,build/%.o,$(SRC))
DEP = $(OBJ:.o=.d)

all: build/cstar build/pentest

build/cstar: $(OBJ)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJ) -lcurl

# Legacy alias (until v0.4): `pentest` runs the same driver. Falls back to a
# copy where symlinks are unavailable.
build/pentest: build/cstar
	ln -sf cstar $@ 2>/dev/null || cp -f build/cstar $@

build/%.o: src/%.cpp build/runtime_embed.h | build
	$(CXX) $(CXXFLAGS) -MMD -MP -c -o $@ $<

build/embed: tools/embed.cpp | build
	$(CXX) $(CXXFLAGS) -o $@ $<

build/runtime_embed.h: $(RT_SRC) $(RT_OBJ) $(RT_CPU) tools/embed.cpp build/embed | build
	build/embed $@ $(RT_SRC) $(RT_OBJ) $(RT_CPU)

# Precompiled runtime object, embedded into the driver at link time.
$(RT_OBJ): $(RT_SRC) | build
	$(CC) $(RT_CFLAGS) -I runtime -c runtime/cstar_rt.c -o $@

# Build-machine ISA fingerprint for the embedded object, computed by the same
# code the driver uses at run time (src/cpu_fingerprint.cpp). Empty when
# cpuid is unavailable; the driver then compiles the runtime itself.
build/cpufp: tools/cpufp.cpp src/cpu_fingerprint.cpp src/cpu_fingerprint.h | build
	$(CXX) $(CXXFLAGS) -o $@ tools/cpufp.cpp src/cpu_fingerprint.cpp

$(RT_CPU): build/cpufp | build
	build/cpufp > $@

build:
	mkdir -p build

# ---- Windows: build-win/cstar.exe, cross-built from Linux/WSL ----------------
# The same driver sources with src/platform_win.cpp in place of
# src/platform_posix.cpp, built with llvm-mingw (docs/development/
# building-and-testing.md § "Building cstar.exe for Windows"). WINCXX
# defaults to ~/toolchains/llvm-mingw when present, else the compiler on
# PATH. Only the runtime sources are embedded (no precompiled object or CPU
# fingerprint yet), so this driver compiles the runtime itself on first use.
# Statically linked (no MinGW DLLs); an 8 MiB main-thread stack like Linux's
# default, for the recursive-descent front end.
WINCXX ?= $(firstword $(wildcard $(HOME)/toolchains/llvm-mingw/bin/x86_64-w64-mingw32-clang++) x86_64-w64-mingw32-clang++)
WIN_CXXFLAGS = -std=c++17 -Wall -Wextra -O2 -Isrc -Ibuild-win
WIN_LDFLAGS = -static -Wl,--stack,8388608
WIN_SRC = $(filter-out src/platform_posix.cpp,$(SRC)) src/platform_win.cpp
WIN_OBJ = $(patsubst src/%.cpp,build-win/%.o,$(WIN_SRC))

windows: build-win/cstar.exe

build-win/cstar.exe: $(WIN_OBJ)
	$(WINCXX) $(WIN_CXXFLAGS) $(WIN_LDFLAGS) -o $@ $(WIN_OBJ) -lshell32

build-win/%.o: src/%.cpp build-win/runtime_embed.h | build-win
	$(WINCXX) $(WIN_CXXFLAGS) -MMD -MP -c -o $@ $<

build-win/runtime_embed.h: $(RT_SRC) tools/embed.cpp build/embed | build-win
	build/embed $@ $(RT_SRC)

build-win:
	mkdir -p build-win

# ---- The Windows SDK folder: build-win/sdk ----------------------------------
# bin/cstar.exe beside toolchain/ — llvm-mingw's Windows-hosted clang trimmed
# to x86-64 C by tools/sdk/make-toolchain.sh — which cstar.exe finds by itself
# (SPEC §10), so the folder needs nothing on PATH. TOOLCHAIN_WIN is the
# extracted llvm-mingw-20261104-ucrt-x86_64.zip (docs/development/
# building-and-testing.md § "Building the Windows SDK").
TOOLCHAIN_WIN ?= $(HOME)/toolchains/llvm-mingw-win
SDK = build-win/sdk

sdk: $(SDK)/bin/cstar.exe $(SDK)/toolchain/LICENSE.TXT $(SDK)/README.txt $(SDK)/LICENSE.txt

$(SDK)/bin/cstar.exe: build-win/cstar.exe
	mkdir -p $(SDK)/bin
	cp $< $@

$(SDK)/toolchain/LICENSE.TXT: tools/sdk/make-toolchain.sh
	@test -f "$(TOOLCHAIN_WIN)/bin/clang.exe" || { echo "error: no Windows-hosted llvm-mingw in $(TOOLCHAIN_WIN); see docs/development/building-and-testing.md, Building the Windows SDK" >&2; exit 1; }
	bash tools/sdk/make-toolchain.sh "$(TOOLCHAIN_WIN)" $(SDK)/toolchain

$(SDK)/README.txt: tools/sdk/README.txt
	mkdir -p $(SDK)
	cp $< $@

$(SDK)/LICENSE.txt: LICENSE
	mkdir -p $(SDK)
	cp $< $@

test: build/cstar build/pentest
	bash tests/run_tests.sh

# From WSL, in a checkout under /mnt/<drive>; TEST_JOBS parallel cases. Every
# case runs through the SDK's cstar.exe and its bundled compiler.
TEST_JOBS ?= 4
test-windows: build/cstar sdk
	bash tests/run_tests_windows.sh -j $(TEST_JOBS)

clean:
	rm -rf build build-win

.PHONY: all windows sdk test test-windows clean

-include $(DEP) $(WIN_OBJ:.o=.d)
