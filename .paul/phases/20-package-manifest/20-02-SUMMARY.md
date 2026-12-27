---
phase: 20-package-manifest
plan: 02
subsystem: modules
tags: [packages, cstar.lock, sha256, git, cache, editor]

requires:
  - "20-01: cstar.toml, imports from packages, SPEC §16"
provides:
  - "write_lock, read_lock, package_checksum, same_repository, version_suits (src/lockfile.cpp)"
  - "imports of installed packages from git; LinkResult.packages lists them with folder and checksum"
  - "every compilation compares the files of the used packages with cstar.lock (src/main.cpp)"
  - "tests/pkg/install.py: an independent writer of both formats"
affects: [21 add and install]

key-files:
  created: [src/lockfile.h, src/lockfile.cpp, tests/pkg/install.py]
  modified: [SPEC.md, src/manifest.h, src/manifest.cpp, src/modules.h, src/modules.cpp, src/main.cpp, src/diagnostics.h, src/diagnostics.cpp, src/platform.h, src/platform_posix.cpp, src/platform_win.cpp, Makefile, tests/pkg/run.sh, tests/run_tests.sh, tests/run_tests_windows.sh, editors/vscode/src/extension.js, editors/vscode/test/smoke.js, docs/guide/packages.md, docs/README.md, docs/development/building-and-testing.md, CLAUDE.md, CHANGELOG.md]

key-decisions:
  - "cstar.lock is accepted only as cstar writes it, line ends aside"
  - "files are compared before a compilation, not on a cached run; the checksum is part of the cache key"
completed: 2026-12-27
---

# Phase 20 Plan 02: cstar.lock and installed packages Summary

**A program imports packages from git by the commit in `cstar.lock`, and cstar refuses files that differ from the recorded checksum. Verified on Linux; the Windows code compiles without warnings and has not run.**

## Acceptance Criteria Results

| Criterion | Status | Evidence (Linux) |
|---|---|---|
| AC-1 installed packages can be imported | Pass | pkg_lock: run, build, check, start, another folder, CRLF lock file; a stand-in `git` on PATH was never started |
| AC-2 only the recorded code is compiled | Pass | pkg_changed (16 kinds of change), pkg_lock_errors (every message of §16.6) |
| AC-3 the formats are exact | Pass on Linux | 600 random packages, 51 600 lock files (50 000 mutated) under ASan/UBSan: equal to the Python implementation. Windows open |
| AC-4 nothing else changes | Pass | A/B 514 cases, 0 differ (rt_tcp_refused varies under either driver); cached run with a 60 MiB package 6.6 ms, with a small one 6.9 ms; CI=true make test 560/0; smoke 1786/0; docs 422 links, 72 samples; make, make windows sdk 0 warnings |

- All pkg checks under ASan/UBSan: no report. Eight repeats: 0 bad.
- Planted bugs, each caught: links ignored, hidden files ignored, checksum not in the cache key, the package's own version not compared, `build` without the comparison.
- `check` with the 60 MiB package: 372 ms.

## Task Commits

1. Lock file and checksum `0baecdd`
2. Imports of installed packages `f2c46ab`
3. Checks, editor, guide `974ccd1`

## Deviations from Plan

1. **Errors can be held back** (`Diagnostics::hold`): a changed file often breaks an import first. Only the message about the package is printed then.
2. **`cstar.lock` has the owner rule of `cstar.toml`** (Linux).
3. **`platform::file_kind`** instead of a link test: it also gives the size, so a file over the limit is not read.
4. A shared library in a package is compared before a compilation, not each time the program runs. SPEC §16.6 says so.

## Deferred / open

- All pkg_* checks on Windows: next push.
- Windows paths over 260 characters in the package folder: 21-01.
