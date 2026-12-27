# cstar — build system.
# Produces build/cstar (CLI driver + frontend + codegen) with the embedded
# runtime sources (build/runtime_embed.h, generated from runtime/cstar_rt.*).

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
# The -Wno- flags (src/main.cpp kClangFlags, SPEC §10) silence clang 18's
# "invalid feature combination" warning on CPUs that report AVX10 next to
# AVX-512, which would otherwise fail the warning-free build there.
RT_CFLAGS = -std=c11 -O3 -march=native -Wno-unknown-warning-option \
            -Wno-invalid-feature-combination
# The runtime sources embedded in every driver. cstar_rt_win.c is the
# runtime's Windows layer: cstar_rt.c includes it only when _WIN32 is set.
RT_SRC = runtime/cstar_rt.c runtime/cstar_rt.h runtime/cstar_rt_win.c
RT_OBJ = build/cstar_rt.o
RT_CPU = build/cstar_rt.cpu

SRC = src/main.cpp src/lexer.cpp src/parser.cpp src/semantic.cpp \
      src/diagnostics.cpp src/codegen.cpp src/modules.cpp \
      src/platform_posix.cpp src/sha256.cpp src/cpu_fingerprint.cpp \
      src/manager.cpp src/manifest.cpp src/lockfile.cpp \
      src/packages.cpp src/git.cpp src/installer.cpp src/scaffold.cpp
OBJ = $(patsubst src/%.cpp,build/%.o,$(SRC))
DEP = $(OBJ:.o=.d)

all: build/cstar

# libstdc++ and libgcc are linked in, so the driver needs only glibc (2.34+)
# and runs on older distributions than the build machine (the Linux
# packages, make dist-linux). The driver itself calls no libcurl function;
# the programs it builds link -lcurl (platform::program_link_args()).
build/cstar: $(OBJ)
	$(CXX) $(CXXFLAGS) -static-libstdc++ -static-libgcc -o $@ $(OBJ)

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
SDK_FILES = $(SDK)/bin/cstar.exe $(SDK)/toolchain/LICENSE.TXT $(SDK)/README.txt $(SDK)/LICENSE.txt

sdk: $(SDK_FILES)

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

# ---- Shareable packages: dist/ ----------------------------------------------
# make dist writes the Windows setup program and zip, the Linux .deb and
# .tar.gz, and SHA256SUMS (docs/development/building-and-testing.md §
# "Building the packages"). Every name comes from the version string in
# src/main.cpp; the .deb spells a pre-release with "~" so that Debian sorts
# 0.4.0~preview.1 before 0.4.0. The Windows file properties need a numeric
# X.X.X.X version. Needs makensis (apt: nsis) and python3.
#
# LINUX_CSTAR is the driver the Linux packages carry. build/cstar needs the
# glibc of the machine that built it (2.38 on Ubuntu 24.04); for packages that
# also run on Ubuntu 22.04 and Debian 12, build the driver on Ubuntu 22.04:
#   sudo tools/dist/linux/build-portable.sh /root/cstar-jammy build/jammy/cstar
#   make dist LINUX_CSTAR=build/jammy/cstar
# CI (.github/workflows/ci.yml, job dist) builds the same driver in an
# ubuntu:22.04 container and runs the same make dist. make-packages.sh reads
# the glibc version the driver needs and writes it into the .deb's Depends and
# the README.
#
# VERSION and DIST can be overridden to build the same packages under another
# version, e.g. the older set CI's install tests upgrade from:
#   make dist-windows dist-linux VERSION=0.3.99-upgradetest DIST=dist-old
# (the files are renamed and versioned; the cstar inside is the same build).
LINUX_CSTAR ?= build/cstar
VERSION := $(shell sed -n 's/^constexpr const char kVersion\[\] = "\(.*\)";$$/\1/p' src/main.cpp)
DEB_VERSION = $(subst -,~,$(VERSION))
VI_VERSION = $(firstword $(subst -, ,$(VERSION))).0
DIST = dist
WIN_NAME = cstar-$(VERSION)-windows-x64
LINUX_NAME = cstar-$(VERSION)-linux-x86_64
DEB_NAME = cstar_$(DEB_VERSION)_amd64.deb
WINCC ?= $(firstword $(wildcard $(HOME)/toolchains/llvm-mingw/bin/x86_64-w64-mingw32-clang) x86_64-w64-mingw32-clang)

dist: dist-windows dist-linux
	$(MAKE) --no-print-directory sums

# The checksums of the four packages. A release signs the setup after
# make dist, so it runs make sums again afterwards (order below).
sums:
	cd $(DIST) && sha256sum $(WIN_NAME)-setup.exe $(WIN_NAME).zip $(DEB_NAME) $(LINUX_NAME).tar.gz > SHA256SUMS
	@cat $(DIST)/SHA256SUMS

# ---- Signing (docs/development/code-signing.md) -------------------------------
# What ships for Windows is signed in two rounds, because the setup and the
# zip pack their files compressed:
#   make windows sdk build-win/pathedit.exe
#   sign build-win/sdk/bin/cstar.exe build-win/pathedit.exe   (round 1)
#   make dist                     (packs the signed files; rebuilds nothing,
#                                  as signing keeps each file's mtime)
#   sign dist/<setup>.exe                                      (round 2)
#   make sums winget              (hash the signed setup)
# CI signs through SignPath Foundation when the repository has its secret,
# otherwise with a throwaway test certificate: tools/dist/windows/sign-test.sh
# (a v* tag without the secret is not signed at all).

# The version being built (src/main.cpp kVersion); CI checks a release tag
# against it.
print-version:
	@echo $(VERSION)

dist-linux: $(DIST)/$(LINUX_NAME).tar.gz $(DIST)/$(DEB_NAME)

# One run writes both Linux packages (tools/dist/linux/make-packages.sh).
$(DIST)/$(LINUX_NAME).tar.gz $(DIST)/$(DEB_NAME) &: $(LINUX_CSTAR) LICENSE tools/dist/linux/make-packages.sh tools/dist/linux/install.sh tools/dist/linux/README.txt
	bash tools/dist/linux/make-packages.sh $(LINUX_CSTAR) $(VERSION) $(DIST)

dist-windows: $(DIST)/$(WIN_NAME)-setup.exe $(DIST)/$(WIN_NAME).zip

# The setup's PATH helper (tools/dist/windows/pathedit.c).
build-win/pathedit.exe: tools/dist/windows/pathedit.c | build-win
	$(WINCC) -std=c11 -Wall -Wextra -O2 -municode -static -o $@ $< -luser32

$(DIST)/$(WIN_NAME)-setup.exe: tools/dist/windows/cstar.nsi build-win/pathedit.exe $(SDK_FILES)
	mkdir -p $(DIST)
	makensis -WX -V2 -DVERSION=$(VERSION) -DVI_VERSION=$(VI_VERSION) \
	  -DSDK=$(CURDIR)/$(SDK) -DPATHEDIT=$(CURDIR)/build-win/pathedit.exe \
	  -DOUTFILE=$(CURDIR)/$@ tools/dist/windows/cstar.nsi

# The SDK folder as is, under one top folder named like the zip.
$(DIST)/$(WIN_NAME).zip: $(SDK_FILES)
	mkdir -p $(DIST)
	rm -rf build-win/$(WIN_NAME) $@
	cp -a $(SDK) build-win/$(WIN_NAME)
	cd build-win && python3 -m zipfile -c $(CURDIR)/$@ $(WIN_NAME)
	rm -rf build-win/$(WIN_NAME)

# winget manifests for the setup (tools/dist/winget/make-manifests.py), in
# dist/winget/manifests/c/cstar/cstar/<version>/, checked against the setup
# by tests/dist/check_winget_manifests.py (needs python3-yaml). WINGET_URL is
# where the setup will be published; the manifests name <WINGET_URL>/<setup>.
# Not part of dist: SHA256SUMS lists the five packages only.
WINGET_URL ?= https://github.com/Lord-hiren/cstar/releases/download/v$(VERSION)

winget: $(DIST)/$(WIN_NAME)-setup.exe
	rm -rf $(DIST)/winget
	python3 tools/dist/winget/make-manifests.py $< $(VERSION) $(WINGET_URL) $(DIST)/winget
	python3 tests/dist/check_winget_manifests.py --self-test $(DIST)/winget $<

test: build/cstar
	bash tests/run_tests.sh

# From WSL, in a checkout under /mnt/<drive>; TEST_JOBS parallel cases. Every
# case runs through the SDK's cstar.exe and its bundled compiler.
TEST_JOBS ?= 4
test-windows: build/cstar sdk
	bash tests/run_tests_windows.sh -j $(TEST_JOBS)

clean:
	rm -rf build build-win $(DIST) tests/cases/lib/ffi

.PHONY: all windows sdk dist dist-windows dist-linux sums winget print-version test test-windows clean

-include $(DEP) $(WIN_OBJ:.o=.d)
