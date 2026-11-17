---
phase: 05-platform-layer
plan: 02
subsystem: driver-platform
tags: [windows-port, cstar-exe, llvm-mingw, win32, cpuid, cross-compile, check-differential, a-b-proof]

# Dependency graph
requires:
  - phase: 05-platform-layer
    provides: "05-01: src/platform.h (one OS interface), platform_posix.cpp, the built-in SHA-256"
provides:
  - "src/cpu_fingerprint.{h,cpp} + tools/cpufp.cpp: a cpuid ISA fingerprint for the embedded runtime object (no /proc/cpuinfo)"
  - "src/platform_win.cpp: the Win32 implementation of platform.h (UTF-8 <-> UTF-16, errno mapping, CreateProcessW)"
  - "make windows: build-win/cstar.exe, cross-built from WSL with llvm-mingw (static, Windows 10+ system DLLs only)"
  - "SPEC §10/§14.2 Windows rules; a Windows-vs-Linux check differential over every test program"
affects: [Phase 6 runtime port (gen.c path, run/build on Windows), Phase 7 bundled compiler (llvm-mingw candidate), Phase 9 Windows CI, Phase 10 installers]

# Tech tracking
tech-stack:
  added: ["llvm-mingw 20261104 (clang 23.1.5 + lld + MinGW-w64 UCRT), in WSL at /root/toolchains/llvm-mingw"]
  patterns:
    - "A second OS is one more implementation file: platform_win.cpp is the only file with Windows headers"
    - "Strings cross the platform interface as UTF-8; Win32 errors become errno so messages read as on Linux"
    - "Prove a port with a differential against the reference build, reducing every difference to a named cause"
    - "Windows binaries built in WSL are tested as real Windows processes through interop (.bat via cmd.exe for env/PATH control)"

key-files:
  created:
    - src/platform_win.cpp
    - src/cpu_fingerprint.h
    - src/cpu_fingerprint.cpp
    - tools/cpufp.cpp
  modified:
    - src/platform.h
    - src/platform_posix.cpp
    - src/main.cpp
    - src/modules.cpp
    - Makefile
    - SPEC.md
    - docs/development/building-and-testing.md
    - docs/guide/cli.md
    - CHANGELOG.md

key-decisions:
  - "Toolchain: llvm-mingw (checkpoint) — same clang as Linux, compiles the runtime's vector extensions, redistributable"
  - "run_program returns bool and hands back the exit code: Windows exit codes such as 0xC000013A are negative as int"
  - "clang is searched in the PATH entries only (never the current folder, unlike CreateProcess's own search)"
  - "The console is switched to UTF-8 while cstar.exe runs and restored at exit; std streams are binary (no \\r\\n)"

patterns-established:
  - "Windows output must be byte-identical to Linux: every proof counts CR bytes (0)"
  - "A path difference is only accepted after normalising C:\\... <-> /mnt/c/...; anything else is a failure"

# Metrics
duration: ~24 min from the plan commit to the last task commit (excluding the checkpoint wait; toolchain download, A/B, Windows proofs and fresh clone included)
started: 2026-11-17T07:00:42Z
completed: 2026-11-17T07:24:43Z
description: "A native cstar.exe: llvm-mingw cross-build (make windows), src/platform_win.cpp, cpuid fingerprint; --version/usage/check identical to Linux (check over 374 files: 0 unexplained differences); Linux A/B 368/368"
type: Summary
about: "cstar"
---

# Phase 5 Plan 02: A native cstar.exe — Summary

**cstar now has a Windows driver.** `make windows` cross-builds `build-win/cstar.exe` from WSL with llvm-mingw. It
needs only Windows' own DLLs. `--version`, `--help`, usage errors and `check` behave exactly as on Linux, and Linux
is byte-identical to before. The embedded runtime object is now matched by a cpuid fingerprint, the same on every
OS, instead of `/proc/cpuinfo`.

| Check | Result |
|---|---|
| Linux A/B vs `869de6e` (368 test programs) | **368/368** byte-identical (stdout, stderr, exit) |
| CLI parity, `cstar.exe` vs `build/cstar` (16 invocations) | **16/16** identical, exit codes included |
| `check` differential (374 files: 368 cases + 6 module fixtures) | 368 identical, 6 differ only by absolute-path form, **0 unexplained** |
| Windows rules (`;` CSTAR_PATH, `\` paths, no clang, `%TEMP%`, cache dir, `.exe` output, UTF-8 paths) | all pass |
| CR bytes in any Windows output | **0** |
| Gates | make and `make windows` warning-free; make test **382/0**; smoke 1363/0; check_docs 323 links / 0 broken + 53 samples; fresh clone (incl. `make windows` and the fresh `.exe`) green |

## Performance

| Metric | Value |
|--------|-------|
| Duration | ~24 min of commits from the plan (07:00:42Z) to the last task commit (07:24:43Z), plus the checkpoint |
| Started | 2026-11-17T07:00:42Z (plan) |
| Completed | 2026-11-17T07:24:43Z (last task commit) |
| Tasks | 3 of 3 (auto) + 1 checkpoint (decision: llvm-mingw) |
| Commits | `0dcf5dd` (plan), `29d6196`, `57e97ea`, `ace8f7d` |
| Diff | 18 files, +1165 / −117 (`platform_win.cpp` 725 lines) |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: A cpuid fingerprint instead of /proc/cpuinfo | ✅ Pass | No `/proc/cpuinfo` in `src/` or the Makefile. Build-time (`build/cpufp`) and run-time fingerprints match. With a clang shim and an empty cache, a cold run makes 1 clang call (embedded object used). A test build with a bogus embedded fingerprint makes 2 (runtime compiled) |
| AC-2: The Windows toolchain is chosen | ✅ Pass | llvm-mingw chosen at the checkpoint. Recorded in STATE and in PROJECT Key Decisions. Only it was downloaded, into WSL `/root/toolchains`; the tarball sha256 was logged. Nothing was installed on Windows |
| AC-3: A native cstar.exe | ✅ Pass | `make windows` is warning-free. `--version` prints `cstar 0.3.0`; `--help`/`-h` exit 0; every usage error exits 2. stdout and stderr are byte-identical to Linux, with 0 CR bytes |
| AC-4: `check` behaves exactly as on Linux | ✅ Pass | 374 files from the repo root, with relative paths. The 6 differences are module paths printed as `C:\…\lib\x.cst` instead of `/mnt/c/…/lib/x.cst` (`imp_cycle`, `imp_from`, `imp_module`, `imp_unused`, `lib/cycle_a`, `lib/cycle_b`); after normalisation they are identical |
| AC-5: Windows path and file rules | ✅ Pass | `CSTAR_PATH=nonexistent-dir;C:\…\mods` resolves the import, and unset it gives Linux's error. Entry paths with `\` resolve imports (9 `imp_` cases). With no clang, `build` and `run` print Linux's two-line message and exit 1. The isolated `%TEMP%` is left empty, and the real `%TEMP%` had 0 `cstar-*` folders before and after. The cache folder is created in `LOCALAPPDATA\cstar`, or `XDG_CACHE_HOME\cstar`. `build hello.cst` targets `hello.exe`. SPEC §10/§14.2 were updated without renumbering |
| AC-6: Linux is unchanged | ✅ Pass | A/B 368/368 against the recorded `869de6e` outputs. 05-01 proved the plan's A (`389db6c`'s driver) identical to them. make test 382/0, smoke 1363/0, check_docs 0 broken, fresh clone green |

## Accomplishments

- **One codebase, two operating systems.** The Windows port of the driver is one 725-line file. `main.cpp` and
  `modules.cpp` gained only path-rule calls; the compiler pipeline is untouched.
- **Windows behaves like Linux, byte for byte.** Every message, exit code and newline matches, including on paths
  with non-ASCII characters. The `check` differential shows the front end gives the same result on the whole suite.
- **The CPU check is portable.** The cpuid fingerprint replaces `/proc/cpuinfo`, which Windows doesn't have. It
  ignores the hypervisor bit, so a VM no longer looks different from its host.
- **A repeatable Windows test setup on a Linux toolchain.** The `.exe` is built in WSL and run as a real Windows
  process; `cmd.exe` batch files control `PATH`, `%TEMP%` and `%LOCALAPPDATA%`.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Plan | `0dcf5dd` | docs | Plan 05-02 (toolchain survey, Windows rules, proof design) |
| Task 1: cpuid fingerprint | `29d6196` | feat | `cpu_fingerprint.{h,cpp}`, `tools/cpufp.cpp`; Makefile writes `build/cstar_rt.cpu` with `build/cpufp`; `current_cpu_flags` deleted; docs |
| Checkpoint | — | decision | llvm-mingw 20261104 downloaded into WSL `/root/toolchains`; a smoke `.exe` ran through interop |
| Task 2: Windows support in the driver | `57e97ea` | feat | SPEC §10/§14.2; `platform.h` additions; `platform_win.cpp`; path rules in `modules.cpp`/`main.cpp`; `make windows`; `.gitignore` |
| Task 3: proof and docs | `ace8f7d` | docs | "Building cstar.exe for Windows", cli.md "On Windows", CHANGELOG Added/Changed, CLAUDE.md, architecture.md |

Plan metadata: committed with this SUMMARY (phase transition commit).

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `src/platform_win.cpp` | Created | Win32 implementation of the platform layer. UTF-16 command line → UTF-8, binary std streams, UTF-8 console (restored at exit), files via `CreateFileW`, mkdir -p over `\`/`/`/UNC, `GetFinalPathNameByHandleW`, `%TEMP%` scratch dirs, `%LOCALAPPDATA%` cache, identity from the module file, `CreateProcessW` with CRT-correct quoting and inheritable std handles, Ctrl+C left to the child, cache-less cleanup with retry |
| `src/cpu_fingerprint.{h,cpp}`, `tools/cpufp.cpp` | Created | cpuid leaves 1, 7.0, 7.1 and 0x80000001, plus XCR0. The same text at build time and run time |
| `src/platform.h` | Modified | `init_process`, `path_list_separator`, `is_path_separator`, `is_absolute_path`, `exe_suffix`, `get_env`; `run_program(…, int* exit_code) → bool` |
| `src/platform_posix.cpp` | Modified | The POSIX versions (unchanged behaviour) |
| `src/main.cpp` | Modified | UTF-8 args via `init_process`; `default_output` is separator-aware and adds `.exe`; cache entries `<key>.exe` on Windows (`.bin` on POSIX); cpuid fingerprint; the new `run_program` contract |
| `src/modules.cpp` | Modified | `path_dirname`/`is_absolute`/`join` follow the platform; `;`-split `CSTAR_PATH` via `get_env`; sources are read with `platform::read_file` |
| `Makefile` | Modified | `build/cpufp`; the `windows` target (`build-win/`, embeds the runtime sources only, `-static -Wl,--stack,8388608 -lshell32`); `clean` removes `build-win` |
| `.gitignore` | Modified | `build-win/` |
| `SPEC.md` | Modified | §10: the fingerprint wording and an "On Windows" rule list; §14.2: `;` on Windows |
| `docs/development/building-and-testing.md` | Modified | The "Building cstar.exe for Windows" section; the fingerprint paragraph; smoke count 1363 |
| `docs/guide/cli.md` | Modified | "On Windows" section; the `CSTAR_PATH` row; which environment variables Windows reads |
| `CHANGELOG.md` | Modified | Unreleased: Added `cstar.exe`; Changed: cpuid fingerprint |
| `CLAUDE.md`, `docs/internals/architecture.md`, `docs/internals/runtime.md`, `docs/performance/optimization.md` | Modified | `make windows`, `platform_win.cpp`, fingerprint wording |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| llvm-mingw for `cstar.exe` (checkpoint) | Same clang as Linux; compiles GCC vector extensions; redistributable; MSVC can't compile the runtime | One compiler family everywhere; the first candidate for the Phase 7 bundled compiler |
| `run_program` → `bool` plus an exit-code out-parameter | A Windows exit code such as `STATUS_CONTROL_C_EXIT` (0xC000013A) is negative as an `int`, so "negative = could not start" was ambiguous | Exit codes pass through intact on Windows; POSIX callers unchanged in behaviour |
| `clang` looked up in the `PATH` entries only, as `clang.exe` | `CreateProcess`'s own search tries the current folder first; a planted `clang.exe` must not run | `.cmd`/`.bat` wrappers are not found (deferred) |
| The console code page is set to UTF-8 while running and restored at exit | Binary streams write UTF-8 bytes; a legacy console code page would garble them, and leaving it changed would affect the user's shell | Correct text on consoles; redirected output is unaffected |
| An 8 MiB main-thread stack for `cstar.exe` | Linux's default; the recursive-descent front end must accept the same nesting on both | Same limits on both OSes |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 2 | Needed for correctness on Windows; Linux unchanged (A/B) |
| Scope additions | 3 | Small, documentation and hardening |
| Deferred | 1 | Logged to STATE (Phase 6/7) |

**Total impact:** none on Linux behaviour. The Windows driver is more robust than the plan required, with no
scope creep into `run`/`build`.

### Auto-fixed Issues

**1. [Interface] `run_program`'s int return could not carry Windows exit codes**
- **Found during:** Task 2.
- **Issue:** 05-01's contract was ">= 0 is an exit code, < 0 is a failure". Windows codes like 0xC000013A are
  negative as `int`.
- **Fix:** `bool run_program(…, int* exit_code)`. POSIX returns false only when exec fails, so its behaviour is
  unchanged.
- **Verification:** A/B 368/368; make test 382/0.
- **Commit:** `57e97ea`.

**2. [Encoding] Module sources were read with a narrow-path `std::ifstream`**
- **Found during:** Task 2, while surveying file access.
- **Issue:** MinGW's `ifstream` uses the ANSI code page, so a module under a non-ASCII folder could not be opened.
- **Fix:** `read_source` uses `platform::read_file` (UTF-16 on Windows). Also, a cache-less run's binary is named
  `program` plus `exe_suffix()`.
- **Verification:** the `check` differential over all imports; `ünïcødé/` paths checked on Windows. A/B identical.
- **Commit:** `57e97ea`.

### Scope Additions

1. CLAUDE.md, `architecture.md` and the Makefile comment describe `make windows` and `platform_win.cpp`.
2. A stale `building-and-testing.md` paragraph left by Task 1 (the old `/proc/cpuinfo` "flags line") was rewritten,
   and its smoke count was corrected from 1294 to 1363.
3. The 8 MiB stack and the PATH-only `clang` search (see Decisions).

### Deferred Items

- **For the Windows `run`/`build` path (Phase 6/7)**, logged in STATE:
  - `codegen.cpp` writes `gen.c` with a narrow-path `std::ofstream`, which fails if `%TEMP%` has non-ASCII
    characters (codegen was out of bounds for this plan);
  - paths over 260 characters need `\\?\` or a long-path manifest;
  - `clang` is found as `clang.exe` only, not through `.cmd`/`.bat` wrappers.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| `cmd.exe` is not on WSL's `PATH` here (interop doesn't append the Windows PATH) | Called `/mnt/c/Windows/System32/cmd.exe` |
| `cmd.exe /c rules.bat` started outside the batch file's folder | Passed the batch file by its Windows path (`wslpath -w`) |
| `set -e` in the toolchain script reported the smoke `.exe`'s deliberate exit 7 as a failure | It proved exit-code passthrough; the output was read as such |
| The plan names the A build `389db6c`; the A/B used the recorded `869de6e` outputs | 05-01 proved those identical (368/368), so it is the same baseline |

## Next Phase Readiness

**Ready:**
- Phase 6 can port `runtime/cstar_rt.c` against a working Windows driver and toolchain. `make windows` already
  embeds the runtime sources, and the driver compiles the runtime when there is no precompiled object.
- The platform layer is proven on two OSes, so `run`/`build` on Windows need no driver redesign. The child-process
  model, exit-code passthrough and cache-less cleanup are implemented, but untested until a program can be built.
- Windows verification has a ready setup: build in WSL, run through interop, use `.bat` files for env/PATH control.

**Concerns:**
- `run`/`build` on Windows need, beyond the runtime port: WinHTTP or libcurl for the HTTP builtins; a Windows
  version of `-march=native` and `-lm -lcurl` in the clang command; the deferred `gen.c` path issue.
- The llvm-mingw Windows-hosted toolchain is large (182 MB download); Phase 7 must size the bundled compiler.

**Blockers:**
- None

---
*Built with PAUL Framework v1.4 · https://chrisai.cv/skool · https://youtube.com/@chris-ai-systems*
*Phase: 05-platform-layer, Plan: 02*
*Completed: 2026-11-17*
