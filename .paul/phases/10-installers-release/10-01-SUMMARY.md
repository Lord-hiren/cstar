---
phase: 10-installers-release
plan: 01
subsystem: cli, modules, editor, bench
tags: [legacy-names, pentest, cst, cstar-path, vscode, bench, D-11]

requires:
  - phase: 02-rename-to-cstar
    provides: the cstar names and the "legacy until v0.4" promise this plan keeps
provides:
  - one name: no pentest command, no .pen/.pent sources or modules, no $PENTEST_PATH, no editor pentest.* names
  - a usage error with a rename hint for .pen/.pent paths
  - bench tooling on .cst and build/cstar (D-11 closed)
affects: [10-02 editor on Windows, 10-05 release notes]

key-files:
  modified: [SPEC.md, docs/contracts/m1-semantics.md, src/main.cpp, src/modules.cpp, Makefile, tests/run_tests.sh, editors/vscode/src/extension.js, editors/vscode/package.json, editors/vscode/test/smoke.js, bench/run.sh, CHANGELOG.md]

key-decisions:
  - "A .pen/.pent path gets a second error line naming the .cst file; .pentest gets none"
  - "The no-alias check asks make -n, so a stale build/pentest from an older build doesn't fail it"
  - "Bench runners keep the internal `pen` labels and compile-pen.txt so new output lines up with recorded results"

completed: 2026-12-14
description: "The legacy Pentest names are gone from the driver, module search, Makefile, harness, editor and bench tooling; .pen/.pent paths get a rename hint"
type: Summary
about: "cstar"
---

# Phase 10 Plan 01: Legacy-name removal and D-11 Summary

**cstar 0.4 has one name: `pentest`, `.pen`/`.pent`, `$PENTEST_PATH` and the editor's `pentest.*` names are
removed, old file names get a rename hint, and the bench tooling runs on `.cst` and `build/cstar`.**

## Performance

| Metric | Value |
|--------|-------|
| Completed | 2026-12-14 (one session) |
| Tasks | 3 of 3 completed |
| Files changed | 87 outside `.paul/` (+523 / −472; 27 of them renames) |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: only .cst, with a helpful error | Pass | `run`/bare/`build`/`check` on `.pen`/`.pent` → exit 2, both lines; `.pentest` rejected without the hint; `--help` clean (check `legacy_extensions_rejected`) |
| AC-2: modules from .cst only, $PENTEST_PATH ignored | Pass | `.pen`, `.pent`, `__init__.pen` modules → `cannot find module`, exit 1; `$PENTEST_PATH` ignored, `$CSTAR_PATH` works (check `module_path`) |
| AC-3: no pentest command built or tested | Pass | `rm -rf build && make`: 0 warnings, no `build/pentest`; harness needs only `build/cstar`; `test_linux_packages.sh` no longer links it (check `no_legacy_alias`) |
| AC-4: editor knows only cstar names | Pass | No `pentest.*` settings, commands or `.pen`/`.pent` association; only `cstar.*`, the `cstar` CLI and `CSTAR_PATH`; smoke 1388/1388; the old install's removal is kept |
| AC-5: bench on .cst / build/cstar (D-11) | Pass | 27 files `git mv`ed; generators write `.cst`; runners call `build/cstar`; `run.sh` gives `pentest-m1` `.pen` copies; no recording runner was run |
| AC-6: specs/docs agree, everything green | **Partial** | Docs, SPEC (no renumbering), CHANGELOG *Removed* and the four local gates are green. **CI on the pushed branch was not run**: the branch isn't pushed (no GitHub credentials on this machine; you chose to unify first). `make windows` isn't verified either (no llvm-mingw here) |

## Verification Results

- `make` → 0 warnings; `build/pentest` absent after a clean `build/`
- `make test` → `passed: 403 failed: 0`; the 3 rewritten checks failed on the previous driver (`legacy_extensions_rejected`, `no_legacy_alias`, `module_path`)
- `node editors/vscode/test/smoke.js` → 1388 passed, 0 failed (15 failed against the previous extension)
- `python3 tests/check_docs.py` → links 340/0 broken; samples 55 passed, 1 skipped
- Bench: `build/cstar build` + run of startup, m2b/while_int (= C++ twin), varq/cross_scope (= twin), hpcbench/collatz, http_speed (built only); `run.sh`'s copy-and-build with a chmod'ed copy of `pentest-m1` on int_loop = C++ twin
- Leftover grep: only the deliberate mentions (removal sentences, the hint and its tests, `run.sh`/`pentest-m1`, history, `imp_module`/`nint_loop` data)

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Task 1: SPEC, driver, modules, Makefile, harness | `38718e9` | feat | SPEC §2/§10/§14.2 + contract first; `.cst` only with the rename hint; `.cst` modules only; no `build/pentest`; checks d2/h/j rewritten |
| Task 2: editor extension | `40aae50` | feat | `cstar.*` only; smoke asserts absences; README, editor-extension.md, install script |
| Task 3: bench (D-11), docs, CHANGELOG | `69cf973` | feat | `.cst` workloads, `build/cstar` runners, guides/README/CLAUDE.md, CHANGELOG *Removed*; `__pycache__/` ignored |
| State after APPLY | `9dc3e7c` | docs | STATE, paul.toml, ledger; D-11 closed |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| Hint text `rename it to '<path minus ext>.cst' (the .pen/.pent extensions were removed in cstar 0.4)` as a second line of the usage error | Tells the user the exact fix; SPEC §10 quotes it (normative) | Changing it means SPEC + harness together |
| `no_legacy_alias` uses `make -n build/pentest` / `make -n -B all` instead of `[ -e build/pentest ]` | A developer's stale `build/pentest` would otherwise fail `make test` after pulling | Robust on old checkouts and in the `.deb` suite |
| Keep the runners' internal `pen` labels and `compile-pen.txt` | `run-m2c.sh` reads recorded m2b files by those keys | New runs line up with `bench/results/` |
| Keep the editor's `~/Projects/Pentest/build/<name>` developer fallback | A checkout folder path, not a legacy name in the plan's list | Can go with 10-02 (SDK discovery) |

## Deviations from Plan

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 3 | Small; no scope creep |
| Scope additions | 1 | `.gitignore` gets `__pycache__/` |
| Deferred | 3 | Below |

**Auto-fixed**
1. **`no_legacy_alias` check design**: first draft tested the file's presence; changed to ask make (see Decisions). Task 1.
2. **Lost comment edits**: `git checkout -- bench/cases` (restoring the M1 cases after a generator test) also undid the `.cpp`-twin and `cross_scope.cst` header fixes; redone before the commit. Task 3.
3. **Committed `.pyc`**: `py_compile` left `tools/hpcbench/__pycache__/run.cpython-312.pyc`; removed from the commit (amend, local) and `__pycache__/` ignored. Task 3.

**Plan expectation that didn't hold:** "run both generators and check git status shows only the renames." `gen-m2b.py` matches its cases byte for byte; `gen.py` does not, which predates this plan (see Deferred).

**Not done:** AC-6's CI run and `make windows` (see AC table).

### Deferred Items
- **gen.py vs the M1 cases:** `bench/gen.py` writes M1 syntax (`function f0(a):`, needed by `pentest-m1`, rejected by today's cstar); the checked-in `bench/cases/*.cst` use current syntax, so every `run.sh` rewrites 7 tracked files. Documented in `benchmarking.md`. Fix: have `run.sh` generate into `bench/bin/m1src/` instead of `bench/cases/`. (S)
- **`bench/tools/pentest-m1` is stored as 100644**: not executable after checkout, so `run.sh` stops at its `-x` check. Fix: `git update-index --chmod=+x` (the plan's boundary kept it unchanged). (S)
- **CI for 10-01**: push `phase-10-v04-release` (with `main` and `phase-9-windows-ci`) once credentials exist, and confirm all 8 jobs, including `windows-test` and both install jobs.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| No llvm-mingw on this machine | Windows build left to CI |
| No GitHub credentials on this machine | Push and CI deferred; your call |

## Next Phase Readiness

**Ready:** 10-02 (the editor on Windows) starts from an extension with one settings path and one CLI name;
the CHANGELOG *Removed* entry is ready for the 0.4.0 release notes (10-05).

**Concerns:** AC-6's CI half is open until the branch is pushed; the removal touches the Windows driver only
through shared code (`main.cpp`, `modules.cpp`), which CI's `windows-test` covers.

**Blockers:** None for planning 10-02.

---
*Phase: 10-installers-release, Plan: 01*
*Completed: 2026-12-14*
