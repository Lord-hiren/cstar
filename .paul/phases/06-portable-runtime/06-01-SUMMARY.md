---
phase: 06-portable-runtime
plan: 01
subsystem: runtime-platform
tags: [windows-port, runtime, cstar-rt-win, mingw, ucrt, setjmp, crlf, nan-spelling, wsl-interop, test-harness]

# Dependency graph
requires:
  - phase: 05-platform-layer
    provides: "05-02: the native cstar.exe (platform_win.cpp, make windows, llvm-mingw in WSL)"
provides:
  - "runtime/cstar_rt_win.c: the runtime's Windows layer behind cs_os_* (POSIX versions stay in cstar_rt.c)"
  - "Programs run on Windows byte-identically: 369/369 cases through cstar.exe run"
  - "make test-windows: tests/run_tests_windows.sh + tools/wsl-clang.c (test-only forwarding clang.exe)"
  - "Two platform-neutral rules (SPEC first): cstar's own nan/inf spelling; input() strips \\r\\n on every OS"
affects: [06-02 HTTP on Windows, Phase 7 bundled compiler (replaces the forwarding clang.exe), Phase 9 Windows CI, a later speed phase (allocator)]

# Tech tracking
tech-stack:
  added: []
  patterns:
    - "Runtime OS seam: cs_os_* declared at the top of cstar_rt.c; POSIX bodies inline, Windows bodies in a file included last so <windows.h> reaches nothing else"
    - "Never let the C library spell a value the SPEC defines (nan/inf): spell it in the runtime"
    - "Prove a port end to end through the real driver, faking only where the compiler runs"

key-files:
  created:
    - runtime/cstar_rt_win.c
    - tools/wsl-clang.c
    - tests/run_tests_windows.sh
    - tests/cases/bi_input_crlf.cst
    - tests/cases/bi_input_crlf.in
    - tests/cases/bi_input_crlf.out
  modified:
    - runtime/cstar_rt.c
    - runtime/cstar_rt.h
    - src/main.cpp
    - src/codegen.cpp
    - src/codegen.h
    - src/platform.h
    - src/platform_posix.cpp
    - src/platform_win.cpp
    - Makefile
    - SPEC.md

key-decisions:
  - "input() strips \\r\\n on every OS; this matches Python on Windows only (SPEC §5.11.5 item 17), corrected from the plan's claim"
  - "On Windows the compiler gets a NUL stdin; the program owns the driver's stdin"
  - "On MinGW x86-64, setjmp records no frame (plain register restore): 1M raise/catch 873 ms -> 171 ms"
  - "The behaviour-choice checkpoint was not needed: no libm or error-classification difference in the suite"

patterns-established:
  - "Time Windows programs inside the program (clock()) or after a warm-up: the first run of a new .exe pays a virus scan"
  - "Paths handed to a Windows process from WSL must be relative (or C:\\...), never /mnt/..."

# Metrics
duration: ~4 h of commits from the plan (07:57Z 17 Nov) to the docs commit (17:02Z 18 Nov), including an overnight pause and an unrelated log review; working time ~2.5 h
started: 2026-11-17T07:57:45Z
completed: 2026-11-18T17:02:21Z
description: "cstar programs run on Windows: cstar_rt_win.c (binary streams, UTF-8 console, clocks, UTF-8 open(), 64-bit offsets), portable nan/inf and CRLF input rules; 369/369 cases through cstar.exe run, Linux A/B 368/368"
type: Summary
about: "cstar"
---

# Phase 6 Plan 01: The runtime on Windows — Summary

**cstar programs now run on Windows and give the same output as on Linux.** Every test program, compiled and run
through the native `cstar.exe`, matches its expected stdout, stderr and exit code byte for byte. The runtime's few OS
calls go through `cs_os_*` functions: Linux keeps its code, and Windows gets `runtime/cstar_rt_win.c`. Linux output is
unchanged apart from the approved `\r\n` rule for `input()`. HTTP on Windows is next (06-02).

| Check | Result |
|---|---|
| Windows: every case through `cstar.exe run` | **369/369** (368 + `bi_input_crlf`), no CR in stderr |
| Windows end-to-end | **5/5**: cache hit with no compiler; cache-less run leaves `%TEMP%` empty; `build` → `.exe` runs directly; uncaught error exit 1; non-ASCII `%TEMP%` |
| Linux A/B vs `869de6e` | **368/368** byte-identical (after the last runtime change) |
| nan/inf formats vs the old driver | identical (31 lines, every format type) |
| Runtime and generated C, `-Wall -Wextra` | warning-free on Linux clang and `x86_64-w64-mingw32-clang` |
| Gates | make / make windows warning-free; make test **383/0**; smoke 1363/0; check_docs 323 links / 0 broken + 53 samples; fresh clone with `make test-windows` green |

## Performance

| Metric | Value |
|--------|-------|
| Duration | plan 07:57Z 17 Nov → last task commit 17:02Z 18 Nov; ~2.5 h of work (an overnight pause and an unrelated log review in between) |
| Tasks | 3 of 3 (auto); checkpoint not needed |
| Commits | `9348e7d` (plan), `edf01b2`, `dcc07c9`, `8c681c6` |
| Diff | 22 files, +1071 / −92 |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: The runtime compiles for Windows, warning-free | ✅ Pass | `cstar_rt.c` compiles with `-Wall -Wextra` on both compilers, and so does a generated `gen.c` with `try`. Windows API code lives only in `cstar_rt_win.c`. `cstar_rt.c` keeps `#ifndef _WIN32` guards around its POSIX code and libcurl |
| AC-2: Every test program runs on Windows exactly as on Linux | ✅ Pass | 369/369 with the sidecar rules; 0 CR bytes in stderr; stdout byte-exact. That includes `file_line_edges`, whose `.out` holds an intentional CR |
| AC-3: The Windows run path works end to end | ✅ Pass | All 5 end-to-end checks pass. A non-ASCII `%TEMP%` works because `gen.c` is now written through `platform::write_file` |
| AC-4: Two platform-neutral rules, SPEC first | ✅ Pass | SPEC §5.6 has the non-finite spellings; §5.11.2 has `input()` and `\r\n`; §5.11.5 has the new item 17. `bi_input_crlf` passes on both OSes |
| AC-5: Linux unchanged apart from the CRLF rule | ✅ Pass | A/B 368/368; make test 383/0; smoke; check_docs; fresh clone |
| AC-6: HTTP on Windows fails cleanly until 06-02 | ✅ Pass | `cs_http_perform` on Windows returns `"0\nHTTP is not available on Windows yet (cstar v0.4)"` after the usual argument checks. SPEC §10 says so |

## Accomplishments

- **The runtime is portable.** Its OS calls are now nine `cs_os_*` functions plus three more found along the way:
  line reading, unlocked `getc` and aligned lane buffers. On Windows they use binary std streams, a UTF-8
  console (restored at exit), `GetSystemTimePreciseAsFileTime`/QPC clocks, `_wfopen` with UTF-8 paths,
  `_fseeki64`/`_ftelli64`/`_fstat64`, `_aligned_malloc` and `_getc_nolock`.
- **The real Windows run path is proven.** `make test-windows` drives `cstar.exe run` for every case:
  - `gen.c` in `%TEMP%`;
  - the runtime object cached in `%LOCALAPPDATA%`;
  - linking;
  - the program as a child process, with its exit code and cleanup.

  Only the compiler process is borrowed from WSL.
- **Exceptions are fast on Windows.** MinGW's `setjmp` made every `longjmp` an SEH unwind. Turning that off made
  raise/catch 5× faster: 1 million raise/catch now take 171 ms, against 59 ms on Linux.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Plan | `9348e7d` | docs | Plan 06-01 (survey of the runtime's OS surface, UCRT formatting checks) |
| Task 1: port the runtime | `edf01b2` | feat | `cs_os_*` seam, `cstar_rt_win.c`, nan/inf spelling, CRLF input, `long double` assertion, `program_link_args`, `generate_c_source`, SPEC, `bi_input_crlf` |
| Task 2: the suite on Windows | `dcc07c9` | test | `tools/wsl-clang.c`, `tests/run_tests_windows.sh`, `make test-windows`; compiler stdin fix; `setjmp` without SEH |
| Checkpoint | — | decision | Not needed (no behaviour choice arose) |
| Task 3: docs | `8c681c6` | docs | building-and-testing, cli.md, CHANGELOG, CLAUDE.md, architecture/runtime internals |

Plan metadata: committed with this SUMMARY.

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `runtime/cstar_rt_win.c` | Created | The Windows `cs_os_*` functions and the HTTP placeholder (208 lines) |
| `tools/wsl-clang.c` | Created | Test-only `clang.exe`: `C:\` → `/mnt/c`, forwards to the WSL cross compiler |
| `tests/run_tests_windows.sh` | Created | Every case through `cstar.exe`, end-to-end checks, timing |
| `tests/cases/bi_input_crlf.*` | Created | CRLF input on every OS (`.in` with 6 CR bytes) |
| `runtime/cstar_rt.c` | Modified | `cs_os_*` seam with POSIX bodies; `cs_nonfinite_text`; CRLF in `input()`; HTTP section guarded |
| `runtime/cstar_rt.h` | Modified | 80-bit `long double` assertion; MinGW `setjmp` without frame |
| `src/main.cpp`, `src/codegen.{h,cpp}` | Modified | `generate_c_source` + `platform::write_file`; link args from the platform |
| `src/platform.h`, `platform_posix.cpp`, `platform_win.cpp` | Modified | `program_link_args()`; Windows compiler stdin = NUL |
| `Makefile` | Modified | `RT_SRC` (embeds `cstar_rt_win.c`); `test-windows`; `WINCC` |
| `SPEC.md` | Modified | §5.6 non-finite spellings; §5.11.2 `input()`; §5.11.5 item 17; §10 Windows programs; §11 code generation step |
| `CHANGELOG.md`, `CLAUDE.md`, `docs/development/building-and-testing.md`, `docs/guide/cli.md`, `docs/internals/{architecture,runtime}.md` | Modified | Windows runs, testing, rules |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| `input()` strips `\r\n` on every OS | Identical behaviour everywhere; a Windows console ends lines with `\r\n` | **Correction:** the plan said "Python already does this". Only Python on Windows does; on Linux Python keeps the `\r`. Recorded as SPEC §5.11.5 item 17 |
| Compiler stdin = NUL on Windows | The `bi_input` failure showed a compiler wrapper (`wsl.exe`) consuming the program's stdin | Robust against any wrapper; POSIX unchanged |
| `setjmp(BUF)` → `_setjmp(BUF, NULL)` on MinGW x86-64 | No SEH handlers or destructors sit between a landing pad and its raise; the unwind made raise/catch 5× slower | Header-only change; generated C text unchanged |
| Keep `generate_c(program, path)` and add `generate_c_source` | `docs/contracts/m1-semantics.md` names `generate_c` | No contract change; the driver uses the string form |
| Use the compiler's `__LDBL_MANT_DIG__` instead of `<float.h>` | `<float.h>` macros could clash with names in generated programs | Header stays free of new public names |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 3 | Needed to compile or run on Windows; Linux unchanged |
| Scope additions | 2 | Small; documentation accuracy |
| Deferred | 1 | Windows allocator speed, logged in STATE |

**Total impact:** no behaviour change on Linux beyond the planned CRLF rule. Every fix is guarded by the Windows suite.

### Auto-fixed Issues

**1. [Build] Three POSIX/glibc calls the plan's survey missed**
- **Found during:** Task 1 (the first MinGW compile).
- **Issue:** `aligned_alloc`, `getdelim` and `getc_unlocked` don't exist in the Windows C runtime. Also, `_aligned_malloc`
  blocks must be released with `_aligned_free`.
- **Fix:** `cs_os_aligned_alloc`/`cs_os_aligned_free` (the vector pool's only allocation and free sites),
  `cs_os_getline` (one stream lock per line, keeps NUL bytes), `cs_os_getc_unlocked`.
- **Verification:** both compilers warning-free; A/B 368/368; Windows file cases pass.
- **Commit:** `edf01b2`.

**2. [Driver] The compiler consumed the program's stdin on Windows**
- **Found during:** Task 2 (`bi_input`, `bi_input_crlf` read `None`).
- **Fix:** `run_command` gives the compiler the NUL device as stdin.
- **Verification:** 369/369, including both input cases.
- **Commit:** `dcc07c9`.

**3. [Harness] Linux absolute paths passed to cstar.exe**
- **Found during:** Task 2 (default build and the non-ASCII `%TEMP%` checks failed).
- **Fix:** relative paths for everything handed to Windows processes. A check confirmed that no stray `C:\mnt` was
  created.
- **Commit:** `dcc07c9`.

### Scope Additions

1. SPEC §11's code-generation step and `architecture.md` now describe `generate_c_source`.
2. `docs/internals/runtime.md` describes the `cs_os_*` seam.

### Deferred Items

- **Windows allocation speed:** allocation-heavy code runs about 2.9× slower than on Linux. Windows' `malloc` is
  slower than glibc's: 1 million small lists take 81 ms against 28 ms, while arithmetic is equal. Candidates are a
  bundled allocator such as mimalloc, or an arena. Logged in STATE for Phase 7 or a later speed phase.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| The first exception timing (908 ms) included the virus scan of a freshly written `.exe`; an empty program also took ~0.9 s | Timing moved inside the program (`clock()`), after a warm-up run; the harness and docs say so |
| The nan/inf test program used `1e308`, which cstar has no literal for | `float("1e308")` |
| A sandbox had no Python for the CSV review (unrelated user request) | Used JavaScript |

## Next Phase Readiness

**Ready:**
- 06-02 can add HTTP for Windows behind the existing `cs_http_perform` seam. The placeholder is in
  `cstar_rt_win.c`, and `program_link_args()` is where a Windows library such as `-lwinhttp` would go.
- `make test-windows` is the Windows gate, and it can check an HTTP implementation against a local server.

**Concerns:**
- WinHTTP vs libcurl is still open. It decides what the SDK ships, and whether error strings and HTTP/2-3 behaviour
  match Linux.
- The forwarding `clang.exe` is a test convenience. Phase 7 must replace it with a real Windows clang, and a cache
  key in `%LOCALAPPDATA%` that also covers the compiler.

**Blockers:**
- None

---
*Built with PAUL Framework v1.4 · https://chrisai.cv/skool · https://youtube.com/@chris-ai-systems*
*Phase: 06-portable-runtime, Plan: 01*
*Completed: 2026-11-18*
