---
phase: 09-cross-platform-ci
plan: 01
subsystem: testing / CI
tags: [ci, github-actions, windows, git-bash, msys2, llvm-mingw, artifacts, annotations]

# Dependency graph
requires:
  - phase: 08-program-arguments
    provides: "the Windows harness with the argenv check (tests/argenv/run_windows.ps1)"
provides:
  - "tests/run_tests_windows.sh runs from WSL and natively in Git Bash on Windows, choosing by itself"
  - "CI jobs windows-build (cross-built SDK, cached llvm-mingw, artifact) and windows-test (the suite on a Windows runner)"
  - "Failures and counts reported as public GitHub annotations"
affects: [09-02 (packages built in CI), Phase 10 (release pipeline), every future change (tested on Windows before landing)]

# Tech tracking
tech-stack:
  added: ["GitHub Actions windows-2022 runner", "actions/cache (llvm-mingw downloads)", "actions/upload-artifact / download-artifact (the SDK)", "actions/setup-python (HTTP check)"]
  patterns:
    - "One harness, two hosts: detect WSL vs MSYS2 with uname and convert paths with wslpath / cygpath"
    - "A check that cannot run reports SKIP; CI=true turns any skip into a failure"
    - "CI output a public reader needs goes into annotations (raw logs need a sign-in)"

key-files:
  created:
    - .paul/phases/09-cross-platform-ci/09-01-SUMMARY.md
  modified:
    - tests/run_tests_windows.sh
    - .github/workflows/ci.yml
    - docs/development/building-and-testing.md
    - CLAUDE.md

key-decisions:
  - "Git Bash, not a PowerShell/Python port: it is what Git for Windows and the runners already have"
  - "Cache the llvm-mingw downloads (~310 MB), unpack each run, instead of caching 1.3 GB of trees"
  - "The harness provides <drive>:\\tmp when missing; the 5 /tmp cases stay unchanged"

patterns-established:
  - "Environment fixtures belong to the harness, not to edited test cases"

# Metrics
duration: ~1 h of work (plan 2026-12-08 17:01Z; apply 2026-12-09 17:12Z → 17:30Z, three CI runs)
started: 2026-12-08T17:01:15Z
completed: 2026-12-09T17:33:38Z
description: "Every push is now tested on real Windows: the Windows harness runs natively in Git Bash as well as from WSL, and CI cross-builds the SDK on Linux and runs 387/387 cases + 8/8 end-to-end checks on a Windows runner"
type: Summary
about: "cstar"
---

# Phase 9 Plan 01: Windows in CI — Summary

**Every push and pull request is now tested on real Windows.** The Windows test harness runs natively in Git Bash
as well as from WSL. GitHub CI cross-builds `cstar.exe` and the SDK on Linux and runs the whole Windows suite on a
Windows Server 2022 runner, next to the unchanged Linux gates.

| CI run (`phase-9-windows-ci`) | linux | windows-build | windows-test |
|---|---|---|---|
| 1 — `4934797` | ✅ 117 s | ✅ 95 s | ❌ exit 1 (the log needs a sign-in to read) |
| 2 — `5cbc2e7` (+ annotations) | ✅ 105 s | ✅ 70 s | ❌ 382/387: the 5 `/tmp` cases (no `D:\tmp` on the runner) |
| 3 — `795ca65` (+ drive `\tmp`) | ✅ 127 s | ✅ 64 s (cache hit) | ✅ **387/387 cases, 8/8 end-to-end, 0 skipped** |

| Local gate | Result |
|---|---|
| WSL `make test-windows` | 387/387 + 8/8, 0 skipped (unchanged) |
| Native Git Bash, this PC | 387/387; 7 PASS + `SKIP http_local_winhttp` (no Python here); exit 0. With `CI=true`: exit 1 |
| Linux | make warning-free; make test 403/0 |
| Docs / editor | check_docs 336 links / 0 broken + 55 samples; smoke 1384/0 |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: One Windows harness, two environments | ✅ Pass | WSL: 387/387 + 8/8. Native Git Bash: 387/387 and every end-to-end check PASS except the HTTP SKIP (no Python on this PC). `CI=true` turns the skip into exit 1 with "CI must run every check" |
| AC-2: CI tests Windows on every push and PR | ✅ Pass | `windows-build`: cached downloads, `make windows sdk` warning-free, SDK artifact. `windows-test`: the harness natively on windows-2022 with Python 3.12. The `linux` job is unchanged. Same triggers (push to main/phase-*, PRs to main) |
| AC-3: Seen green on GitHub, documented | ✅ Pass | Run 48360877143: all three jobs `success`, and the notice reads `cases: 387 passed, 0 failed … end-to-end: 8 passed, 0 failed, 0 skipped`. building-and-testing (native Git Bash; CI's three jobs; drive `\tmp`) and CLAUDE.md match the workflow |

## Accomplishments

- **A Windows regression can no longer land unnoticed.** The suite runs on a real Windows machine for every push,
  with HTTP included: the runner has Python, and CI may not skip.
- **The Windows suite runs without WSL.** The same harness runs in any Git for Windows install. This PC, without
  WSL, gave 387/387.
- **CI failures are readable without a GitHub sign-in.** Each failing check, with its diff and stderr, becomes an
  error annotation, and the counts become a notice. That is how run 2's cause was found from here.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Plan | `e299d73` | docs | Plan 09-01 (branch `phase-9-windows-ci` from `main` `d460532`) |
| Task 1: harness in two environments | `bcffc44` | test | WSL / native detection, `winpath`, environment, Python detection, SKIP + `CI=true`, timing without Linux; docs |
| Task 2: Windows jobs in CI | `4934797` | ci | `windows-build`, `windows-test`; CI docs; CLAUDE.md |
| Fix: annotations | `5cbc2e7` | ci | Counts as a notice, failures as error annotations |
| Fix: drive `\tmp` | `795ca65` | test | The harness creates `<drive>:\tmp` when missing and removes it if it made it |
| Docs | `f2ba8e3` | docs | The drive `\tmp` note |

Plan metadata: committed with this SUMMARY.

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `tests/run_tests_windows.sh` | Modified | Two environments; `winpath`; `CSTAR_WIN_PATH` from `SYSTEMROOT`; PowerShell by full path; Python detection; `e2e_skipped` + `CI=true`; drive `\tmp`; one EXIT `cleanup()` |
| `.github/workflows/ci.yml` | Modified | `windows-build` and `windows-test` jobs; the annotation step |
| `docs/development/building-and-testing.md` | Modified | Native Git Bash; CI's three jobs; the drive `\tmp` |
| `CLAUDE.md` | Modified | The CI line |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| Run the existing bash harness in Git Bash | It is on every Git for Windows install and every GitHub Windows runner; no second harness to keep in sync | One harness covers WSL, native Windows and CI |
| Cache the downloads, not the unpacked trees | ~310 MB vs ~1.3 GB; unpacking takes seconds | `windows-build` took 64 s with the cache |
| Provide `<drive>:\tmp` in the harness | `/tmp/x` on Windows means the drive root's `\tmp` (SPEC §10); the cases' Linux assumption is a fixture, not a bug | The cases stay unchanged |
| Annotations for results | `GET …/jobs/{id}/logs` returns 403 without a token, even on a public repo; annotations are public | Failures can be read from anywhere |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 2 | Both found by CI, as intended |
| Scope additions | 1 | The annotation step |
| Deferred | 1 | Node 20 action deprecation |

**Total impact:** the plan was executed as written. CI found two environment issues and both were fixed within the
three attempts the plan allows.

### Auto-fixed Issues

**1. [CI] The windows-test log could not be read**
- **Found during:** Task 2, run 1 (`windows-test` failed; the log API answered 403).
- **Fix:** the workflow step tees the harness output, turns each FAIL/SKIP/error block into a `::error::`
  annotation (newlines as `%0A`), and posts the counts as a `::notice::`. The step's exit code is unchanged.
- **Verification:** the script was checked on a sample log; run 2's annotations showed the 5 failures in full.
- **Commit:** `5cbc2e7`.

**2. [Harness] The 5 `/tmp` cases failed on the runner**
- **Found during:** Task 2, run 2. 382/387 passed. `gc_roots`, `file_line_edges`, `bi_py_reflect`,
  `bi_py_iter` and `bi_py_files` failed with `[Errno 2] No such file or directory: '/tmp/…'`.
- **Cause:** for a Windows program, `/tmp/x` is `\tmp\x` on the current drive. The runner works on `D:` without
  a `D:\tmp`. This PC already had `C:\tmp`, so the cases passed locally by accident.
- **Fix:** the harness makes `<drive>:\tmp` when it is missing and removes it at the end only if it made it. The
  cases are unchanged.
- **Verification:** run 3 is 387/387. The local native run still passes and the toolchain is restored.
- **Commit:** `795ca65`.

### Scope Additions

- **The annotation step** (above). It is permanent, and useful for every future CI failure.

### Deferred Items

- **Node 20 deprecation notices:** GitHub forces `actions/checkout@v4`, `download-artifact@v4` and
  `setup-python@v5` to run on Node 24 and warns about it. They work; move to their Node 24 majors when those tags
  are confirmed (Phase 10 or any CI touch).

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| Raw Actions logs need a GitHub sign-in, even for a public repo | Annotations (see above) |
| The unauthenticated API allows 60 requests an hour | The watcher polls every 3 minutes, and the jobs endpoint is read only once the run has finished |

## Next Phase Readiness

**Ready:**
- **09-02** can add a `packages` job that reuses `windows-build`'s SDK artifact and cache, plus a Linux driver
  built in an `ubuntu:22.04` container, and install-test the setup and `.deb` on the runners.

**Concerns:**
- **`main` on GitHub is still `755837f`.** The branch carries the local-only verification commit `d460532`.
  Merging `phase-9-windows-ci` into `main` is your decision.
- **`windows-test` takes about 2 minutes,** most of it Defender scanning each new `.exe`. That is fine for now.

**Blockers:**
- None

---
*Built with PAUL Framework v1.4 · https://chrisai.cv/skool · https://youtube.com/@chris-ai-systems*
*Phase: 09-cross-platform-ci, Plan: 01*
*Completed: 2026-12-09*
