---
phase: 05-platform-layer
plan: 01
subsystem: driver-platform
tags: [windows-port, platform-layer, posix, sha256, run-cache, refactor, a-b-proof]

# Dependency graph
requires:
  - phase: 04-release-v0-3-0
    provides: "the released 0.3.0 driver (main 869de6e) as the A/B baseline"
provides:
  - "src/platform.h: the driver's only OS interface (files, dirs, temp/cache locations, identity, run_command, run_program)"
  - "src/platform_posix.cpp: the POSIX implementation; the only driver file with POSIX headers"
  - "src/sha256.{h,cpp}: a built-in SHA-256 for the run-cache key; caching no longer needs sha256sum"
  - "Harness check sha256_builtin (FIPS vectors + sha256sum differential); no_sha256sum and cacheless_cleanup follow the new rule"
affects: [05-02 (platform_win.cpp, cpuid fingerprint, cstar.exe), Phase 6 runtime port, Phase 10 installers (one tool fewer)]

# Tech tracking
tech-stack:
  added: []
  patterns:
    - "OS seam: one interface header + one implementation file per platform; the pipeline code stays OS-free"
    - "run_program returns an exit code, so a platform that cannot replace the process (Windows) fits the same caller"
    - "Prove an in-tree reimplementation of a tool by a differential against that tool on random inputs"

key-files:
  created:
    - src/platform.h
    - src/platform_posix.cpp
    - src/sha256.h
    - src/sha256.cpp
    - tests/unit/sha256_test.cpp
  modified:
    - src/main.cpp
    - src/modules.cpp
    - Makefile
    - tests/run_tests.sh
    - SPEC.md

key-decisions:
  - "Process results are a CommandResult (started / exited+code / signal), not a raw waitpid status, so main.cpp has no POSIX macros"
  - "The cache key is hashed even when the toolchain identity cannot be read (as before), rather than disabling caching"
  - "The m1 contract's CLI section stays as the M1 record (already superseded by SPEC §10)"

patterns-established:
  - "A harness check for a changed rule must fail on the previous build (no_sha256sum fails on 869de6e)"

# Metrics
duration: ~39 min from the plan commit to the last task commit (tasks ~7 min of commits; A/B, negative run and fresh clone included)
started: 2026-11-17T05:57:06Z
completed: 2026-11-17T06:36:13Z
description: "The driver's OS access sits behind src/platform.h (POSIX implementation), and the run-cache key uses a built-in SHA-256 — caching no longer needs sha256sum; A/B 368/368 byte-identical; 382/0"
type: Summary
about: "cstar"
---

# Phase 5 Plan 01: Platform layer and built-in SHA-256 — Summary

**The driver is ready for a Windows implementation.** Every OS call it makes now goes through `src/platform.h`.
`src/platform_posix.cpp` is the only driver file with POSIX headers; the `/proc/cpuinfo` fingerprint stays until
05-02. The cache key is hashed by a built-in SHA-256, so the external `sha256sum` (which Windows does not have) is no
longer needed. Linux behaviour is byte-identical.

| Check | Result |
|---|---|
| A/B vs `869de6e` (368 test programs) | **368/368** byte-identical (stdout, stderr, exit) |
| Error paths (missing clang, unreadable source, usage error) | identical text and exit codes |
| SHA-256 | 24 unit checks + `sha256sum` match at 307 lengths |
| Without `sha256sum` | second run served from the cache with no clang on PATH; `$TMPDIR` empty |
| Gates | make warning-free; make test **382/0**; smoke 1363/0; check_docs 320 links / 0 broken + 53 samples; fresh clone green |

## Performance

| Metric | Value |
|--------|-------|
| Duration | ~39 min from the plan commit to the last task commit, including the A/B, negative run and fresh-clone rehearsal |
| Started | 2026-11-17T05:57:06Z (plan) |
| Completed | 2026-11-17T06:36:13Z (last task commit) |
| Tasks | 3 of 3 (auto); Task 1 needed one fix before its qualify passed (below) |
| Commits | `8195d88` (plan), `894c9e7`, `c6fba12`, `8550bda` |
| Diff | 18 files, +853 / −474 |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: One platform layer | ✅ Pass | grep finds no POSIX header or call outside `platform_posix.cpp`, except `/proc/cpuinfo` in `current_cpu_flags`, which is left for 05-02 as planned. `main.cpp` and `modules.cpp` use only `platform.h`. Build warning-free |
| AC-2: The built-in SHA-256 is exact | ✅ Pass | FIPS 180-4 vectors (empty, "abc", 448-bit, 896-bit, 1M 'a') and streaming in uneven chunks: 24 checks. Differential vs `sha256sum`: every length 0–300 plus 64 KiB ± 1 and 1 MiB ± 1, 0 mismatches |
| AC-3: Caching no longer needs sha256sum | ✅ Pass | `no_sha256sum` runs the case twice; the second run has nothing on PATH and succeeds from the cache. It fails on the old driver, as it should. `cacheless_cleanup` forces cache-less runs with an unusable cache dir. SPEC §10/§11.6 and 7 docs updated |
| AC-4: Nothing else changes | ✅ Pass | A/B 368/368 identical; three CLI error paths identical. make test 382/0, smoke 1363/0, check_docs 0 broken; fresh clone of `8550bda` green |

## Accomplishments

- **The Windows port is now one new file.** `platform.h` is already shaped for Windows. `run_program` returns the
  program's exit code where the process cannot be replaced, and process results are a portable `CommandResult`
  instead of a raw `waitpid` status.
- **Users need one tool fewer** (`sha256sum`), on Linux today and Windows next. The digest is exactly the standard
  one, and a test proves it.
- **The refactor is proven safe**: byte-identical output across the whole suite, identical error messages, and a
  rule-changing test shown to fail on the old build.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Plan | `8195d88` | docs | Plan 05-01 (survey: OS surface, Windows tools on this PC) |
| Task 1: platform layer | `894c9e7` | refactor | `platform.h` + `platform_posix.cpp`; `main.cpp`/`modules.cpp` rewired; Makefile |
| Task 2: built-in SHA-256 | `c6fba12` | feat | `sha256.{h,cpp}`, unit test, harness check `sha256_builtin`; the `sha256sum` pipe removed |
| Task 3: tests and docs | `8550bda` | docs | SPEC §10/§11.6; `no_sha256sum` / `cacheless_cleanup` reframed; requirements and counts |

Plan metadata: committed with this SUMMARY.

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `src/platform.h` | Created | The OS interface: files, dirs, temp/cache, `self_identity`, `current_dir`, `run_command` → `CommandResult`, `run_program` |
| `src/platform_posix.cpp` | Created | POSIX implementation (code moved from `main.cpp`/`modules.cpp`, behaviour unchanged) |
| `src/sha256.{h,cpp}` | Created | FIPS 180-4 SHA-256, streaming and one-shot |
| `tests/unit/sha256_test.cpp` | Created | Vectors, streaming, `--file` mode for the differential |
| `src/main.cpp` | Modified | Uses the platform layer; cache key = `sha256_hex(material + version + identity)`; `run_program` for cache hits and the final run |
| `src/modules.cpp` | Modified | `realpath`/`getcwd` → `platform::canonical_path`/`current_dir` |
| `Makefile` | Modified | New sources |
| `tests/run_tests.sh` | Modified | (e) `no_sha256sum` reframed; (l) `cacheless_cleanup` via unusable cache dir; (m) `sha256_builtin`; header: fourteen checks |
| `SPEC.md` | Modified | §10, §11.6: the built-in hash; caching off only without a usable cache dir |
| `CLAUDE.md`, `README.md`, `Installing guide.md`, `docs/guide/{getting-started,cli}.md`, `docs/internals/architecture.md`, `docs/development/building-and-testing.md`, `CHANGELOG.md` | Modified | `sha256sum` dropped from the requirements; the platform layer and hash described; 382 = 368 + 14 |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| `CommandResult` instead of a raw status | `WIFEXITED` and friends are POSIX macros; Windows reports an exit code only | `main.cpp` has no OS macros; the clang error messages are unchanged |
| Keep hashing without the identity if it cannot be read | That was the existing behaviour (the plan text said "return empty") | No behaviour change; noted as a deviation |
| Leave the m1 contract's CLI section untouched | It is already marked "superseded by SPEC §10" and kept as the M1 record | SPEC is the normative source for the cache |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 1 | Needed to build; no behaviour change |
| Scope additions | 1 | One more interface function |
| Deferred | 1 | Logged for 05-02 |

**Total impact:** none on behaviour. A/B is identical and every gate is green.

### Auto-fixed Issues

**1. [Build] `modules.cpp` also used `getcwd` (missed by the survey grep)**
- **Found during:** Task 1 (the first build failed on `PATH_MAX`/`getcwd`).
- **Issue:** the survey pattern listed `realpath` but not `getcwd`. The failed build also meant that run's A/B had
  compared a stale binary, so it was discarded.
- **Fix:** added `platform::current_dir()`. The verify script now refuses to compare unless the build succeeded
  and the binary is newer than the sources.
- **Verification:** rebuild warning-free; A/B 368/368 on the new binary.
- **Commit:** `894c9e7`.

### Scope Additions

1. `platform::current_dir()` was added to the interface (from the fix above).

### Deferred Items

- **For 05-02:** `$CSTAR_PATH` (and the legacy `$PENTEST_PATH`) are split on `:`, and `modules.cpp`'s path helpers
  assume `/`. Windows uses `;` and `\`/drive letters. This is pure path-string logic, not an OS call, so it belongs
  with the Windows implementation.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| A hook rejected a multi-line `sed` command ("control characters") | Ran the substitutions from a `sed -f` script file |
| The first Task 1 verification compared a stale binary (the build had failed) | Discarded; the verify script now checks the build exit code and binary freshness |

## Next Phase Readiness

**Ready:**
- 05-02 can add `src/platform_win.cpp` against a stable, tested interface.
- The Windows driver does not need `sha256sum`.

**Concerns:**
- 05-02 must still:
  - choose the Windows toolchain (leaning llvm-mingw: MSVC cannot compile the runtime and is not redistributable);
  - replace the `/proc/cpuinfo` fingerprint with `cpuid` (driver and Makefile);
  - handle the `;` path-list separator and Windows paths in `modules.cpp`.
- Running a program on Windows needs the runtime port (Phase 6). 05-02 can only prove `--version`, usage and `check`.

**Blockers:**
- None

---
*Built with PAUL Framework v1.4 · https://chrisai.cv/skool · https://youtube.com/@chris-ai-systems*
*Phase: 05-platform-layer, Plan: 01*
*Completed: 2026-11-17*
