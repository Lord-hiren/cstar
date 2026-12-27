---
phase: 20-package-manifest
plan: 01
subsystem: modules
tags: [packages, cstar.toml, toml, imports, spec, editor]

requires: []
provides:
  - "SPEC §16: manifest, imports from packages, versions, cstar.lock, installed packages"
  - "parse_manifest (src/manifest.cpp): the strict TOML subset, first error with line and column"
  - "imports from packages in local folders; each module knows its package (src/modules.cpp)"
  - "tests/pkg/run.sh: pkg_path, pkg_errors, pkg_isolation (both systems), pkg_owner (Linux)"
affects: [20-02 cstar.lock, 21 add and install]

key-files:
  created: [src/manifest.h, src/manifest.cpp, tests/pkg/run.sh, docs/guide/packages.md]
  modified: [SPEC.md, src/modules.cpp, src/modules.h, src/main.cpp, src/frontend.h, src/semantic.cpp, src/platform.h, src/platform_posix.cpp, src/platform_win.cpp, Makefile, tests/run_tests.sh, tests/run_tests_windows.sh, editors/vscode/src/extension.js, editors/vscode/test/smoke.js, docs/guide/modules.md, docs/guide/cli.md, docs/README.md, docs/development/building-and-testing.md, CLAUDE.md, CHANGELOG.md]

key-decisions:
  - "a local file that lies in a dependency's folder is the package's file, wherever it was found"
completed: 2026-12-27
---

# Phase 20 Plan 01: Packages, part 1 Summary

**A project names packages in local folders in `cstar.toml` and imports them by name; SPEC §16 holds the design for versions, the lock file and installed packages. Verified on Linux; the Windows code compiles without warnings and has not run.**

## Acceptance Criteria Results

| Criterion | Status | Evidence (Linux) |
|---|---|---|
| AC-1 the design is written down | Pass, with corrections due in 20-02 | SPEC §16; only §16 headings added. Planning 20-02 found two points to correct (below) |
| AC-2 a package in a folder can be imported | Pass | pkg_path (run, build, check, start; five current folders), pkg_isolation |
| AC-3 mistakes are explained | Pass | pkg_errors (messages of §16.3 with line and column), pkg_owner |
| AC-4 nothing else changes | Pass | A/B 514 cases, 0 differ (rt_tcp_refused varies under either driver); strace: no lookup of cstar.toml without imports; CI=true make test 557/0; smoke 1784/0; docs 422 links, 72 samples; make, make windows sdk 0 warnings |

- 100 000 mutated manifests under ASan/UBSan: no report; the 4 174 accepted ones equal Python's tomllib.
- The linker and reader under ASan/UBSan through all pkg checks: no report. The checks 15 times beside the A/B: 0 bad.
- Planted bugs, each caught: a package that searches the current folder, a path counted from the current folder, no owner test.

## Task Commits

1. SPEC §16 `cdbd8ef`
2. Reader and imports `8f898e5`
3. Checks, editor, guide `1980c7c`

## Deviations from Plan

1. **A fault in the design, fixed:** a package below the current folder (or inside the project) was found as a local file and lost its own dependencies. Its files are now the package's; SPEC §16.4 says so.
2. **A project or package can import itself by its own name.** Otherwise its tests could not reach its `__init__.cst`.
3. **`CSTAR_PROJECT`** tells cstar where to look for `cstar.toml`; the editor checks a copy in another folder.
4. **No go-to-definition in the editor:** the extension has none. Completion and diagnostics understand packages.
5. **`src/semantic.cpp`, `src/frontend.h`:** one function, so that a package can't have a reserved builtin's name.
6. **docs/guide/modules.md had wrong samples** (`name(expand):`), marked no-run. Corrected and run by hand.

## Deferred / open

- The pkg_* checks on Windows: next push.
- For 20-02: §16.6 must accept `\r\n` in `cstar.lock` (git writes it so on Windows), and say when checksums are compared.
