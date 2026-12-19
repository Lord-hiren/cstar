---
phase: 13-ffi-extern
plan: 02
subsystem: interop
tags: [ffi, extern, windows, LoadLibraryExW, test-harness, dll]

requires:
  - phase: 13-ffi-extern (13-01)
    provides: extern blocks and ptr on Linux, the Windows loader (cross-compiled only), library_candidates, cstest.c with CST_EXPORT
provides:
  - one OS-neutral ext_errors expectation
  - resolved relative library paths written with `\` only on Windows (SPEC §15.4)
  - SPEC §15.4 says what "the program's folder" is for `build` and `run`
  - tests/ffi/build.sh --dll; the Windows harness builds cstest.dll with the SDK's clang
  - 3 Windows end-to-end checks (extern_dll_search, extern_retry_win, extern_cache_win), fixtures in tests/winext/
affects: [14-memory (buffer/procmem Windows checks), CI windows-test]

tech-stack:
  added: []
  patterns:
    - "A case that must hold on both OSes finds out the OS from its own behaviour and compares each message with that OS's exact text (check(label, got, want) prints `ok` or both texts)"
    - "Harness scripts that call a Windows compiler convert paths with wslpath/cygpath only when CC ends in .exe"

key-files:
  created: [tests/winext/search.cst, tests/winext/search_found.out, tests/winext/search_missing.out, tests/winext/retry.cst, tests/winext/retry.out, tests/winext/tag.cst]
  modified: [src/modules.cpp, src/modules.h, SPEC.md, tests/cases/ext_errors.cst, tests/cases/ext_errors.out, tests/ffi/build.sh, tests/run_tests_windows.sh, .github/workflows/ci.yml, docs/guide/native-interop.md, docs/development/building-and-testing.md, docs/internals/runtime.md, docs/design/interop-notes.md, CHANGELOG.md, CLAUDE.md]

key-decisions:
  - "Push checkpoint answered \"next\" → recorded as \"later\": the Windows CI run is deferred, as with 10-02 and 10-05"
  - "A resolved path is joined as written: `./r.dll` → `<dir>\\.\\r.dll` on Windows (no normalisation, as on Linux)"
  - "The tests/spikes/interop prototypes are not run on Windows; the real cases supersede c_function/extern_call, buffer/procmem move to Phase 14"

duration: ~25min
started: 2026-12-19T04:45:00Z
completed: 2026-12-19T05:10:00Z
description: "extern and ptr on Windows: OS-neutral ext_errors, `\\` in resolved Windows library paths, the Windows harness builds cstest.dll and checks the §15.4 search rules end to end — locally green; the real-Windows CI run is deferred (no push yet)"
type: Summary
about: "cstar"
---

# Phase 13 Plan 02: extern and ptr on Windows — Summary

**The Windows half of SPEC §15.4 is written, cross-built and checked here. `ext_errors` has one
expectation for both OSes, resolved library paths use `\` on Windows, and the Windows harness builds
`cstest.dll` and runs three new end-to-end checks of the search rules. It has not run on real
Windows yet: the push checkpoint was answered "next" (later).**

## Performance

| Metric | Value |
|--------|-------|
| Duration | ~25 min |
| Tasks | 2 of 2 auto tasks completed; checkpoint (Task 3) deferred |
| Files modified | 20 (6 created) |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: ext_errors holds on both OSes with one expectation | Pass (Linux) / pending (Windows) | Exact §15.8 texts per OS; a deliberately wrong expectation prints `MISMATCH` |
| AC-2: resolved paths on Windows use `\` | Pass | Host unit check of `library_candidates(…, windows=true)`: `a/b/x.dll` from `C:\r\t` → `C:\r\t\a\b\x.dll`; Linux A/B of every case: 0 differences |
| AC-3: the Windows harness builds the DLL, ext cases pass | Written, unverified | Cross-built cstest.dll (`-Wall -Wextra -Werror`) exports all 29 `cst_*` symbols; `bash -n` passes; needs a Windows run |
| AC-4: Windows search rules checked end to end | Written, unverified | extern_dll_search (+ a `run` sub-check), extern_retry_win, extern_cache_win; fixtures run correctly on Linux |
| AC-5: nothing regresses; CI green on real Windows | Local half Pass; CI deferred | make/make windows/make sdk warning-free; make test 467/0; smoke 1473/0; check_docs 62 samples, 367 links |

## Accomplishments

- One `ext_errors.out` for Linux and Windows that still checks every message exactly (no loosened test).
- SPEC §15.4: `\` in resolved Windows paths, and what "the program's folder" means for `build` (the
  output folder) and `run` (the run cache), so a DLL next to a `.cst` file is found only through a path.
- The Windows harness is self-contained for extern: it builds the test DLL with the SDK's own clang
  and proves "program folder + System32 only, never the current folder or PATH".

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Task 1: OS-neutral ext_errors, Windows-form paths | `c378f4a` | feat | SPEC sentence, `library_candidates`, ext_errors rewrite |
| Task 2: harness builds cstest.dll, search checks, docs | `5b85bbf` | feat | build.sh --dll, 3 e2e checks, tests/winext/, docs, CHANGELOG, CLAUDE.md |
| Task 3: push checkpoint | — | — | Answered "next" → deferred |

Plan: `321264d`. State: `43de19c`.

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `src/modules.cpp`, `src/modules.h` | Modified | On Windows, every `/` of a resolved relative path becomes `\` |
| `SPEC.md` | Modified | §15.4: the separator sentence; the program's folder for build/run; status note: Linux and Windows |
| `tests/cases/ext_errors.{cst,out}` | Modified | Finds the OS from the `.dll`-only block; per-OS exact messages |
| `tests/ffi/build.sh` | Modified | `--dll` → `cstest.dll` (`-shared`, no `-fPIC`); Windows paths for a `.exe` compiler |
| `tests/run_tests_windows.sh` | Modified | Builds the DLL before the cases (exit 1 on failure); 3 e2e checks; header comment |
| `tests/winext/*` | Created | search/retry/tag fixtures and expected outputs (`retry.out` has a `@DIR@` placeholder) |
| `.github/workflows/ci.yml` | Modified | Comment only (windows-test also builds the DLL and checks extern) |
| `docs/guide/native-interop.md` | Modified | Removed "next step of 0.5"; run vs build folder; `\` in names tried |
| `docs/development/building-and-testing.md` | Modified | `build.sh --dll`; the Windows harness DLL build and the 3 checks |
| `docs/internals/runtime.md` | Modified | Status: Phase 13, Linux and Windows |
| `docs/design/interop-notes.md` | Modified | Note on 13-02 and the prototypes |
| `CHANGELOG.md`, `CLAUDE.md` | Modified | extern on Linux and Windows; the Windows harness builds cstest.dll |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| Checkpoint "next" = later | Your earlier "next" answers (10-02, 10-05) were recorded as later | Windows CI proof joins the deferred push items |
| extern_retry_win mirrors Linux (the program copies the DLL itself) instead of a signal file | The plan said to mirror run_tests.sh; no timing races | Same mechanism on both OSes |
| No normalisation of `./` in resolved paths | SPEC: "joined as written" | Error shows `<dir>\.\r.dll` |

## Deviations from Plan

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 1 | Expectation detail |
| Scope additions | 2 | Small, in spirit of the plan |
| Deferred | 2 | CI run; prototypes → Phase 14 |

- **Auto-fixed:** retry.out first expected `<dir>\r.dll`; the resolved path is `<dir>\.\r.dll` (joined
  as written). Fixed before commit; the Linux run shows the same `/./` form.
- **Scope additions:** a 4th sub-check in extern_dll_search (`cstar.exe run` does not find a DLL next to
  the source, as the new SPEC sentence says); a `MISMATCH` diagnostic helper in ext_errors so a
  Windows failure prints both texts.
- **Not checkable here:** the host unit check cannot cover a drive-letter absolute string
  (`C:/abs/x.dll`), because `platform::is_absolute_path` is the host's; the real driver always runs on
  its own OS.

### Deferred Items

- Push `phase-13-ffi-extern` and get a green CI run (windows-test with every case and the 3 new checks,
  no skips). Most likely failure points: calling the SDK's `clang.exe` from bash; the exact canonical
  folder in extern_retry_win; `PATH` reaching the Windows program in the bare-.exe sub-check.
- The Windows interop prototypes (`tests/spikes/interop/`): superseded by the real cases for cfunc/extern;
  buffer/procmem move to Phase 14.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| Labels "no slash"/"no backslash" would differ by OS | One label, `one separator` |
| No shellcheck installed | `bash -n` only |

## Next Phase Readiness

**Ready:**
- Phase 14 (`buffer`, process memory) can add Windows checks the same way: fixtures plus e2e checks in
  `run_tests_windows.sh`, the test DLL already built there.

**Concerns:**
- Phases 11–13 have never run on real Windows (nothing pushed since 10-01). A CI round may need fixes.

**Blockers:**
- None for planning Phase 14.

---
*Phase: 13-ffi-extern, Plan: 02*
*Completed: 2026-12-19*
