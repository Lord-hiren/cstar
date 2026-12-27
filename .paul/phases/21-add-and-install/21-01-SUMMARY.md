---
phase: 21-add-and-install
plan: 01
subsystem: packages
tags: [cstar install, git, version choice, security, cache, windows]

requires:
  - "20-02: cstar.lock, checksums, imports of installed packages"
provides:
  - "cstar install (SPEC §16.9): src/installer.cpp; choose_packages and check_files are usable alone"
  - "Git (src/git.cpp): fetch a version or commit, list and read its files"
  - "src/packages.cpp: what the linker and the installer share"
  - "platform: capture_command, remove_tree, unset_env, long paths on Windows"
affects: [21-02 cstar add, 22 cstar new]

key-files:
  created: [src/git.h, src/git.cpp, src/installer.h, src/installer.cpp, src/packages.h, src/packages.cpp, tests/pkg/git_checks.sh, tests/pkg/hostile.py]
  modified: [SPEC.md, src/lockfile.h, src/lockfile.cpp, src/manifest.h, src/manifest.cpp, src/modules.cpp, src/main.cpp, src/platform.h, src/platform_posix.cpp, src/platform_win.cpp, Makefile, tests/pkg/run.sh, tests/run_tests.sh, tests/run_tests_windows.sh, tests/dist/test_linux_packages.sh, docs/guide/packages.md, docs/guide/cli.md, docs/development/building-and-testing.md, CLAUDE.md, CHANGELOG.md]

key-decisions:
  - "only packages reached through the chosen versions are installed and listed; every wish counts for the choice"
  - "a damaged cstar.lock is never replaced silently: restore or delete it"
completed: 2026-12-27
---

# Phase 21 Plan 01: cstar install Summary

**`cstar install` chooses the versions, downloads packages with git, checks and writes them and records them in `cstar.lock`. Verified on Linux; the Windows code compiles without warnings and has not run.**

## Acceptance Criteria Results

| Criterion | Status | Evidence (Linux) |
|---|---|---|
| AC-1 packages from git work from end to end | Pass | pkg_install: cstar.lock equal to install.py's, a second install starts no git, another cache gets the same commits, two installs at a time, a path over 260 characters |
| AC-2 the versions of §16.5 | Pass | 24 000 random graphs (two orders each of 12 000) equal to a Python implementation, with the error texts; pkg_versions; a moved tag changes nothing |
| AC-3 installing does no harm | Pass | pkg_hostile: 26 refused repositories, one accepted byte for byte; under ASan/UBSan; strace (without the three size cases): writes only in the cache and cstar.lock; 100 kills, 73 while running, no half package |
| AC-4 failures are explained, nothing else changes | Pass | pkg_install_errors; A/B 514 cases, 0 differ (rt_tcp_refused varies under either driver); CI=true make test 564/0; smoke 1786/0; docs 423 links, 72 samples; make, make windows sdk 0 warnings |

- Planted bugs, each caught: the wrong end of the wished versions, a moved tag followed, `.git` allowed in a path.
- A public GitHub repository over https was reached; its commit was downloaded and refused, since it is no package.

## Task Commits

1. SPEC and platform `30ff07a`
2. git, version choice, command `31aac26`
3. Checks and guide `a27dcd2`

## Deviations from Plan

1. **Two bugs found by the new checks, fixed:** a tag whose `cstar.toml` names another version was accepted when `cstar.lock` had its commit; the way for servers that refuse commit ids used an invalid refspec.
2. **More names refused:** `.git`, empty parts, bytes that are not UTF-8. A `.git` folder in the cache could run commands when somebody uses git there.
3. **New text for a damaged `cstar.lock`** ("restore it, or delete it"): `install` can't repair it.
4. **The git commits are split differently:** git.cpp is in the second commit, with the code that uses it.

## Deferred / open

- The ten pkg_* checks on Windows, and with them capture_command and the long paths there: next push.
- No real package was installed from a public server; none exists yet.
- The installers do not bring git. `cstar install` says what is missing.
