---
phase: 21-add-and-install
plan: 02
subsystem: packages
tags: [cstar add, cstar.toml, git, versions, security, links, windows]

requires:
  - "21-01: cstar install, Git, the choice of versions, safe writing of packages"
provides:
  - "cstar add (SPEC §16.10): newest version, update, a given version or commit"
  - "edit_manifest (src/manifest.cpp): changes one dependency in cstar.toml, all other bytes stay"
  - "Git::highest_version (src/git.cpp)"
  - "platform: write_new_file (never through a link), copy_permissions"
affects: [22 cstar new and publishing, 23 registry]

key-files:
  created: []
  modified: [SPEC.md, src/manifest.h, src/manifest.cpp, src/lockfile.cpp, src/git.h, src/git.cpp, src/installer.h, src/installer.cpp, src/packages.h, src/packages.cpp, src/modules.cpp, src/main.cpp, src/platform.h, src/platform_posix.cpp, src/platform_win.cpp, tests/pkg/run.sh, tests/pkg/git_checks.sh, tests/run_tests.sh, tests/run_tests_windows.sh, docs/guide/packages.md, docs/guide/cli.md, docs/development/building-and-testing.md, CLAUDE.md, CHANGELOG.md]

key-decisions:
  - "a package chooses its name itself, so it never takes the place of one that is used from another URL"
  - "add and install read cstar.toml and cstar.lock only when they have the lock"
  - "cstar writes no file into a project through a link: a cloned project can contain links"
completed: 2026-12-27
---

# Phase 21 Plan 02: cstar add Summary

**`cstar add <git-url>` finds the newest version of a package, writes it into `cstar.toml` and installs it; `cstar add <name>` updates it. Verified on Linux; the Windows code compiles without warnings and has not run.**

## Acceptance Criteria Results

| Criterion | Status | Evidence (Linux) |
|---|---|---|
| AC-1 one command to use a package | Pass | pkg_add: an empty folder, a project, a folder below one; 1.10.0 taken among 1.2.0, v2.0.0-rc1, v3, v01.20.0, 1.30.0 and a branch named like a tag; a given version and a given commit |
| AC-2 updating | Pass | pkg_add: only the entry changes, old and new are shown, other packages keep their commits; pkg_add_errors: `no version of 'ports' suits everyone`, nothing changes |
| AC-3 the rest of `cstar.toml` is untouched | Pass | 20 000 random files under ASan/UBSan: all other bytes the same, and tomllib reads the old content plus the change |
| AC-4 failures change nothing | Pass | pkg_add_errors: every message, the project compared after each; 100 kills, 46 while running, and a stop at each of the three renames, repaired by `cstar install`; A/B 514 cases, 0 differ (rt_tcp_refused varies under either driver); CI=true make test 566/0; smoke 1786/0; docs 428 links, 72 samples; make, make windows sdk 0 warnings |

- Planted bugs, each caught: versions compared as text, a pre-release taken, `cstar.toml` written before the packages are installed.
- All pkg checks under ASan/UBSan: no report. Six repeats: 0 bad. strace: writes only in the cache, `cstar.toml` and `cstar.lock`.
- Two public GitHub repositories were asked over https: one has no version, one does not exist, and both messages say so.

## Task Commits

1. SPEC, editing `cstar.toml`, platform `4e9d232`
2. The command `6419681`
3. Checks and guide `fbd2647`

Closing the phase: `904de78`, the status note of SPEC §16. It still said that installing is not implemented.

## Bugs found in review, before the commit

Each has a check that fails on the code before the fix.

1. **Any file of the user could be overwritten.** `cstar.toml.new` and `cstar.lock.new` were written through a link of that name, which a cloned project can contain. `cstar install` had this since 21-01; that code was never pushed.
2. **A package could take the place of another one** by calling itself by that name.
3. **Two commands at a time lost entries,** because both files were read before the lock was taken.
4. **`cstar.toml` stayed changed** when `cstar.lock` could not be replaced.
5. **The permissions of `cstar.toml` were lost,** and a read-only one was replaced.
6. **A long list of tags took quadratic time:** 38 s for 100 000 names, now 0.4 s.

## Deviations from Plan

1. **`add` refuses a package whose name is used from another URL.** Changing to a fork takes two steps: delete the line, then `add`.
2. **A `cstar.toml` that something else changed while `add` worked is not replaced** (new message).
3. **`cstar install` changed after all,** for bugs 1 and 3. What it installs and prints is the same.
4. **Files outside the plan:** platform (two new functions), lockfile, packages, modules.

## Deferred / open

- The twelve pkg_* checks on Windows: next push.
- No package has been installed from a public server yet; none exists.
