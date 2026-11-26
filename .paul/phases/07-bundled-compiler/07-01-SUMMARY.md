---
phase: 07-bundled-compiler
plan: 01
subsystem: windows-sdk
tags: [windows-port, sdk, llvm-mingw, bundled-compiler, toolchain-trim, test-harness]

# Dependency graph
requires:
  - phase: 06-portable-runtime
    provides: "06-02: the whole runtime on Windows, make test-windows through cstar.exe (on a forwarding clang shim)"
provides:
  - "build-win/sdk/: bin/cstar.exe + toolchain/ (llvm-mingw clang trimmed to x86-64 C) + README.txt + LICENSE.txt; needs nothing on PATH"
  - "The driver uses <exe dir>/../toolchain/bin/clang[.exe] when present, else clang on PATH (SPEC §10), on every OS"
  - "make test-windows on the real Windows compiler, with Windows' own folders only on PATH; the forwarding shim is gone"
affects: [07-02 installers (they pack build-win/sdk/), Phase 9 CI (make sdk needs the llvm-mingw Windows zip), Phase 10 release (signing, winget)]

# Tech tracking
tech-stack:
  added: ["llvm-mingw 20261104 ucrt x86_64, Windows-hosted (clang 23 + lld + MinGW-w64 UCRT), redistributed trimmed"]
  patterns:
    - "SDK layout: bin/<driver> next to toolchain/bin/<compiler>; the driver finds the compiler relative to its own path, nothing baked in at build time"
    - "The compiler's identity keys the runtime-object cache only, so cached programs still run with the compiler gone"

key-files:
  created:
    - tools/sdk/make-toolchain.sh
    - tools/sdk/README.txt
  modified:
    - src/platform.h
    - src/platform_posix.cpp
    - src/platform_win.cpp
    - src/main.cpp
    - Makefile
    - tests/run_tests_windows.sh
    - SPEC.md
  removed:
    - tools/wsl-clang.c

key-decisions:
  - "Bundle llvm-mingw directly, without the zig/TinyCC comparison (your choice at the re-plan, for installers sooner)"
  - "Compiler identity (size + mtime) goes into the runtime-object key only; it is empty for clang on PATH, so Linux keys are unchanged"
  - "No precompiled runtime object in the SDK: each machine compiles it once with its own -march=native (1.5 s first run)"

patterns-established:
  - "Prove a portable folder by hiding parts of it: the suite runs with the toolchain moved away and checks the cached run and the missing-compiler error"

# Metrics
duration: ~45 min of work after the re-plan (13:40 → 14:09 IST commits, plus verification); the original plan's download stalled across a session break
started: 2026-11-24T18:15:04Z
completed: 2026-11-26T08:42:37Z
description: "A self-contained Windows SDK folder: cstar.exe plus a trimmed llvm-mingw clang (300 MB, 74 MB zipped) it finds by itself; every test program passes on that real compiler with nothing on PATH"
type: Summary
about: "cstar"
---

# Phase 7 Plan 01: The Windows SDK folder with its own compiler — Summary

**`build-win/sdk/` runs cstar on Windows with nothing else installed.** It holds `bin\cstar.exe` and `toolchain\`,
llvm-mingw's clang trimmed to what x86-64 C needs. `cstar.exe` finds that compiler next to itself, so `PATH` can
hold only Windows' own folders. Every test program passes through it. This is the folder 07-02's installers will
put on other people's machines.

| Check | Result |
|---|---|
| Trimmed toolchain | 191 MB zip → 738 MB unpacked → **300 MB** trimmed → **74 MB** trimmed and zipped |
| Speed on Windows | first program on a clean machine **1.5 s** (the runtime compiled once); a new program **161 ms**; a cached run **40 ms** |
| `cmd.exe` with `PATH=C:\Windows\System32;C:\Windows`, fresh `%LOCALAPPDATA%` | `run hello.cst` exit 0, the right output; `build` writes `hello.exe`, which runs on its own; scratch folder left empty |
| Windows suite | make test-windows **369/369** + **7/7** end-to-end, incl. `cache_hit_without_compiler`, `missing_compiler_message`, `http_local_winhttp` (16 s, -j 6) |
| Linux | make test **384/0**; A/B **368/368** identical vs `869de6e` |
| Gates | make / make windows / make sdk warning-free; smoke **1363/0**; check_docs **324** links / 0 broken + 53 samples; fresh clone of `0bd9249`: make, make windows, make sdk, make test 384/0, check_docs, make test-windows 369/369 + 7/7, clean `git status` |

Benchmarks, timed inside the program after a warm-up (ms):

| Workload | Linux | Windows | Ratio |
|---|---:|---:|---:|
| arithmetic | 6 | 5 | 1.0× |
| allocation | 45 | 125 | 2.8× (UCRT `malloc`, the known deferred item) |
| text | 135 | 182 | 1.35× |
| throw/catch ×1 000 000 | 61 | 119 | 2.0× |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: A trimmed, measured llvm-mingw | ✅ Pass | `make-toolchain.sh` keeps the clang launcher, `clang-23.exe`, `ld.lld.exe` and the four DLLs they import, the x86-64 configs, the MinGW C headers, clang's headers and x86-64 builtins, the x86-64 CRT and import libraries, and the licence. Zip sha256 `552191b5…b40f`. Every measurement is in the tables above |
| AC-2: A self-contained SDK folder | ✅ Pass | `make sdk` gives `bin/cstar.exe`, `toolchain/`, `README.txt`, `LICENSE.txt` (303 MB). It works from `cmd.exe` with only Windows' folders on `PATH`: run, build, and the `.exe` on its own. With the toolchain hidden and no clang, the existing message and exit 1 (`missing_compiler_message`) |
| AC-3: The suite runs on the real Windows compiler | ✅ Pass | 369/369 with no CR in any stderr, 7/7 end-to-end. `tools/wsl-clang.c` and its Makefile rule are removed. Linux 384/0, A/B 368/368, smoke 1363/0, check_docs 0 broken, fresh clone (see the gates row) |

## Accomplishments

- **One folder, nothing installed.** The SDK carries its own compiler. A Windows machine needs no Visual Studio, no
  MSYS2 and no `PATH` change.
- **The driver finds its compiler by itself.** `platform::compiler()` looks for `<exe dir>/../toolchain/bin/clang`
  (`clang.exe` on Windows), the same rule on every OS, then falls back to `PATH`. Nothing is baked in at build time,
  so the folder can live anywhere.
- **The tests now use the compiler people will get.** The test-only `clang.exe` that forwarded to WSL is gone. Every
  Windows case is compiled by the SDK's own clang.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Plan (original) | `0711aff` | docs | Measure three compilers, then bundle one |
| Re-plan | `d76fa5b` | docs | Bundle llvm-mingw directly; installers move into 07-02 |
| Task 1: trim and measure | `7fe2904` | feat | `tools/sdk/make-toolchain.sh`; harness takes `CSTAR_WIN_CC_DIR` and a Windows-only `PATH` |
| Task 2: SDK folder and lookup | `5c5822b` | feat | SPEC §10; `platform::compiler()`/`compiler_identity()`; `make sdk`; test-windows on the SDK; shim removed |
| Task 3: docs | `0bd9249` | docs | Building the Windows SDK, cli.md compiler lookup, CHANGELOG, CLAUDE.md, architecture.md |

Plan metadata: committed with this SUMMARY.

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `tools/sdk/make-toolchain.sh` | Created | Copies the x86-64 C subset of a Windows-hosted llvm-mingw tree, in llvm-mingw's layout |
| `tools/sdk/README.txt` | Created | The README at the top of the SDK folder |
| `src/platform.h`, `platform_posix.cpp`, `platform_win.cpp` | Modified | `compiler()` (bundled clang, else `"clang"`) and `compiler_identity()` (`|cc:size:mtime`, empty for PATH clang); Windows uses `GetModuleFileNameW` + `GetFullPathNameW` |
| `src/main.cpp` | Modified | Both clang invocations call `platform::compiler()`; the runtime-object key adds `compiler_identity()` |
| `Makefile` | Modified | `sdk` target (`TOOLCHAIN_WIN`, default `~/toolchains/llvm-mingw-win`); `test-windows` depends on it; the `wsl-clang` rule is removed |
| `tests/run_tests_windows.sh` | Modified | Runs `build-win/sdk/bin/cstar.exe` with Windows' folders only on `PATH`; new checks with the toolchain hidden |
| `tools/wsl-clang.c` | Removed | No longer needed |
| `SPEC.md` §10 | Modified | "Which `clang`" rule (v0.4); the Windows paragraph names the bundled llvm-mingw |
| `docs/development/building-and-testing.md`, `docs/guide/cli.md`, `docs/internals/architecture.md`, `CHANGELOG.md`, `CLAUDE.md` | Modified | The SDK, its build, its tests, the compiler lookup |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| llvm-mingw, without the comparison (re-plan, your choice) | You wanted files to share soon. llvm-mingw already builds and passes `cstar.exe`; zig needs a wrapper and builds its libc on first use; TinyCC can't compile the SIMD kernels | 74 MB download for the SDK; one clang on both OSes |
| The compiler keys only the runtime object | A program binary doesn't depend on which identical-flags clang linked it, and a cached program must run with no compiler | Cached `run` works with the toolchain gone (tested); Linux cache keys unchanged |
| No precompiled runtime object in the SDK | `-march=native` must be the user's CPU, not the build machine's | 1.5 s once per machine, then 161 ms per new program |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Re-plan before execution | 1 | The zig/TinyCC comparison dropped; installers moved into 07-02 |
| Auto-fixed | 1 | A harness-only issue in the check script |
| Scope additions | 1 | Two hidden-toolchain checks instead of one |
| Deferred | 0 | — |

**Total impact:** none on the delivered folder. The plan's tasks ran as written after the re-plan.

### Re-plan

- The original 07-01 measured zig, TinyCC and llvm-mingw before choosing. Its llvm-mingw download broke across a
  session break: the partial zip was corrupt and had to be restarted. Before execution continued, you asked for
  files to share. At the question you chose "Real installer now" and "Windows and Linux". The plan was rewritten to
  bundle llvm-mingw directly (`07-01-PLAN_superseded.md` keeps the old one), and the installers became 07-02.
- The download was finished with 8 parallel range requests, after a single stream stalled at about 0.1 MB/s. The
  zip was checked before extraction.

### Auto-fixed Issues

**1. [Check script] `hello.exe` "is not recognized" from `cmd.exe`**
- **Issue:** `build` had written `hello.exe`, but `cmd` would not run it by bare name. The shell that launches it
  sets `NoDefaultCurrentDirectoryInExePath=1`, so the current folder is not searched.
- **Fix:** the check runs `.\hello.exe`. It then printed the expected line and exited 0. No product change.

### Scope Additions

- The hidden-toolchain step checks two things: a cached program still runs (`cache_hit_without_compiler`), and a
  new program gives the normative missing-compiler error (`missing_compiler_message`). The plan asked only for the
  second.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| The llvm-mingw download was interrupted and the partial zip was corrupt | Re-downloaded as resumable `.part` files with a zip test; extracted with `python3 -m zipfile` (no `unzip` in WSL) |
| Windows Defender scans each new `.exe` on its first run (~0.9 s) | Speed measured inside the program after a warm-up; the 1.5 s cold figure is a real first run |

## Next Phase Readiness

**Ready:**
- **07-02 has a finished folder to pack.** `make sdk` output runs anywhere it is copied: no `PATH` change, no
  registry, no other compiler.
- **The Linux side has the same lookup rule.** A Linux `.tar.gz` can ship `bin/cstar` next to a `toolchain/`
  later, or depend on the system clang (the `.deb` plan).

**Concerns:**
- **Size:** 74 MB zipped and 300 MB installed. Most of it is `libLLVM-23.dll` (78 MB) and `libclang-cpp.dll` (50 MB).
  A smaller build would mean building clang ourselves (out of scope).
- **Unsigned binaries:** SmartScreen will warn on the 07-02 installer until Phase 10 adds signing.
- **Windows allocation** is still 2.8× slower than Linux (deferred).
- **Phase 9 CI** needs the 191 MB llvm-mingw zip, so it should be cached.

**Blockers:**
- None

---
*Built with PAUL Framework v1.4 · https://chrisai.cv/skool · https://youtube.com/@chris-ai-systems*
*Phase: 07-bundled-compiler, Plan: 01*
*Completed: 2026-11-26*
