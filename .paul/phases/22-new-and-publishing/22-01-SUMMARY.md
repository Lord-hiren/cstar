---
phase: 22-new-and-publishing
plan: 01
subsystem: packages
tags: [cstar new, publishing, git, docs, check_docs, windows]

requires:
  - "21-02: cstar add, which the guide and the new files name"
provides:
  - "cstar new (SPEC §16.11): the first files of a program or a package, ready to run"
  - "docs/guide/publishing.md: from `cstar new --package` to a version that others get"
  - "check_docs.py runs the commands of ```console blocks, without a network"
  - "platform: create_file (never replaces anything, leaves no part of a file), make_dir"
  - "is_device_name (src/manifest.cpp): names that Windows keeps for devices"
affects: [23 registry, release of 0.7 (README and INSTALL start with cstar new)]

key-files:
  created: [src/scaffold.h, src/scaffold.cpp, docs/guide/publishing.md]
  modified: [SPEC.md, src/main.cpp, src/manifest.h, src/manifest.cpp, src/installer.cpp, src/platform.h, src/platform_posix.cpp, src/platform_win.cpp, Makefile, tests/pkg/run.sh, tests/run_tests.sh, tests/run_tests_windows.sh, tests/check_docs.py, docs/guide/packages.md, docs/guide/cli.md, docs/guide/getting-started.md, docs/README.md, docs/reference/spec-map.md, docs/reference/known-issues.md, docs/internals/architecture.md, docs/development/building-and-testing.md, docs/development/documentation-guide.md, CLAUDE.md, CHANGELOG.md]

key-decisions:
  - "publishing is git only: a tag for each version, tried with file:// before the push; no cstar publish before there is a registry"
  - "a guide for users is run as a test, with a local repository in place of GitHub"
  - "the guide advises C source over ready-made libraries in packages"
completed: 2026-12-27
---

# Phase 22 Plan 01: cstar new and publishing Summary

**`cstar new hello` makes a program and `cstar new --package ports` a package with a test, both ready to run. A guide leads from there to a version that others get with `cstar add`, and a test runs each of its commands. Verified on Linux; the Windows code compiles without warnings and has not run.**

## Acceptance Criteria Results

| Criterion | Status | Evidence (Linux) |
|---|---|---|
| AC-1 from nothing to a running program | Pass | pkg_new: the printed command is run as printed, for `hello`, `work/deep/hello`, `./x/`, `.`, `my höme/a b`, `it's/R&D` and a folder with other files; `cstar run` there; `cstar add` there |
| AC-2 a package that can be published as it is | Pass | 365 names (65 from planning, 300 random): made, and each test passes; all 24 device names refused. pkg_new: commit, tag, `cstar add` from another project, also from a repository with README and LICENSE; the test fails when the function is changed |
| AC-3 nothing overwritten, nothing left behind | Pass | pkg_new_errors: every message, the folder compared after each; files, folders, links and dangling links in the way; a path too long for the last file only; a full disk. 200 rounds of four commands at once: one wins, its files are whole |
| AC-4 the guide is true | Pass | check_docs.py: 32 commands of the guide, 36 in all, 0 failed; in copies of the guide a wrong line, a failing command and a left-out step are each reported |

- Gates: CI=true make test 568/0; smoke 1786/0; docs 445 links, 72 samples, 36 commands; A/B 514 cases, 0 differ (rt_tcp_refused varies under either driver); make, make windows sdk 0 warnings.
- Planted bugs, each caught: a file overwritten, folders with mode 0700, files left after a failure, a file half written on a full disk, a link as `tests`, a test that can't fail, no quotes in the printed command, quotes only for spaces.
- Both new checks under ASan/UBSan: no report. strace: no other program, no network, only the files it names.

## Task Commits

1. SPEC and the command `b4f2480`
2. Checks `97e8c10`
3. The guide, run as a test `1b1f068`

Between 2 and 3: `66db570`, quotes in the printed command for every folder name, and the check for a full disk.

## Found on the way

1. **The printed command broke for some folders.** Only paths with a space were in quotes; `R&D` or `it's` could not be pasted. Fixed.
2. **An uncaught error in an imported file names the wrong file:** the line of the imported file, with the name of the program's own file. SPEC §9.3 says so, from before there were modules. With packages many more people will see it. Known issue 13; the compiler knows the right file.
3. **A program made by `cstar build` needs a package's ready-made library in cstar's cache,** so it does not run on another computer. The guide says to prefer C source.

## Deviations from Plan

1. **One commit more** (`66db570`).
2. **Files outside the plan:** docs/reference/known-issues.md (issue 13), docs/internals/architecture.md (its source map had none of the package files). tests/pkg/git_checks.sh did not have to change.
3. **`write_new_file` on Windows** uses the new `create_file`, so it leaves no part of a file after an error. What `add` and `install` do is the same.

## Deferred / open

- The fourteen pkg_* checks on Windows: next push.
- Known issue 13: a small plan of its own (codegen and runtime), best before 0.7 is released.
- No package has been published yet. The first one is yours; the guide shows how.
- README.md and INSTALL.md start with `cstar new` when 0.7 is released.
