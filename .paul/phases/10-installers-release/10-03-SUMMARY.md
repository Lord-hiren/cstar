---
phase: 10-installers-release
plan: 03
subsystem: packaging
tags: [nsis, winget, deb, tarball, upgrade, ci]

requires:
  - phase: 07-bundled-compiler
    provides: the NSIS setup, pathedit, make dist
  - phase: 09-cross-platform-ci
    provides: the dist / linux-install / windows-install CI jobs and their test scripts
provides:
  - an upgrade path that is tested on both OSes (older packages built by CI under VERSION=0.3.99-upgradetest)
  - a setup that never half-replaces an install (refuses while cstar runs; exit 3)
  - winget manifests (cstar.cstar, 1.9.0) written and checked by `make winget`
affects: [10-04 signing (the setup that is signed), 10-05 release (fills WINGET_URL, publishes, submits to winget-pkgs)]

key-files:
  created: [tools/dist/winget/make-manifests.py, tests/dist/check_winget_manifests.py]
  modified: [tools/dist/windows/cstar.nsi, tests/dist/test_windows_setup.ps1, tests/dist/test_linux_packages.sh, tools/dist/linux/make-packages.sh, Makefile, .github/workflows/ci.yml]

key-decisions:
  - "NSIS kept for winget (nullsoft, Scope user); no MSI/WiX — decided by approving the plan"
  - "A running program is detected by opening it for writing (FileOpen a), checked in the target folder and an earlier install's folder"
  - "Older packages = same build renamed to 0.3.99-upgradetest; make-packages.sh allows the version mismatch only for -upgradetest"

completed: 2026-12-14
description: "Upgrades over an older version are tested on Windows and Linux, the setup refuses to upgrade while cstar runs, and `make winget` writes checked winget manifests for the NSIS setup"
type: Summary
about: "cstar"
---

# Phase 10 Plan 03: Release-grade installers Summary

**Upgrades are now tested on both OSes, the Windows setup refuses to half-replace a running install, and `make winget`
writes winget manifests that pass the official schemas. Linux is proven here; the Windows upgrade checks and `winget
validate` wait for CI.**

## Performance

| Metric | Value |
|--------|-------|
| Completed | 2026-12-14 (one session) |
| Tasks | 3 of 3 |
| Files changed | 12 outside `.paul/` (+898 / −62); 2 new |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: Windows upgrade, same folder | **Pending CI** | `upgrade_same_folder` written (stray files planted in bin\ and toolchain\; files must equal the SDK; version, PATH once, InstallDir, one Apps entry) |
| AC-2: Windows upgrade from another folder | **Pending CI** | `upgrade_other_folder` (old folder and its PATH entry gone; InstallDir = new folder) |
| AC-3: no mixed install | **Pending CI** | The `.nsi` guard (FindRunning/EnsureNotRunning) compiles with `makensis -WX`. `upgrade_while_running` expects exit 3 with an unchanged tree, then success |
| AC-4: Linux upgrade | Pass | ubuntu:24.04 container: 9/9 including deb_upgrade and tgz_upgrade; suite 403/403 through the upgraded .deb. No old set: SKIP + exit 0; under CI=true: 2 FAIL + exit 1 |
| AC-5: winget manifests | **Pass locally; `winget validate` pending CI** | Valid against the published 1.9.0 JSON schemas (jsonschema); the checker passes, and `--self-test` catches 5/5 corruptions |
| AC-6: documented and gated | Pass | building-and-testing.md, Installing guide, CLAUDE.md, CHANGELOG; make 0 warnings, 403/0, smoke 1419/0, docs green |

## Verification Results

- `makensis -WX` compiled the new and the previous `cstar.nsi` against a dummy SDK.
- PowerShell's parser (`mcr.microsoft.com/powershell` container) found 0 errors in `test_windows_setup.ps1` and `test_run_command_windows.ps1`.
- `docker run ubuntu:24.04 … test_linux_packages.sh new old` with CI=true: `install: 9 passed, 0 failed`.
- `ci.yml` parses as YAML; `bash -n` and `py_compile` pass on the changed scripts.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Plan | `507dd1a` | docs | 10-03 plan |
| Task 1: Windows upgrade | `481021d` | feat | running-program guard, 4 upgrade checks, older packages in CI |
| Task 2: Linux upgrade | `8f6f311` | test | deb_upgrade, tgz_upgrade, the -upgradetest exemption, CI linux-install |
| Task 3: winget + docs | `a1725fa` | feat | make-manifests.py, the checker, `make winget`, CI steps, docs, CHANGELOG |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| NSIS, not MSI | winget supports nullsoft; the setup is already tested; WiX can't be built on Linux, and wixl lacks the custom actions the PATH edit needs | No MSI in v0.4 |
| Detect a running exe by opening it for write | Windows refuses write access to a mapped image; no extra plugin needed | Covers cstar.exe, clang.exe and ld.lld.exe |
| Exit codes 2 and 3 declared in the manifest (invalidParameter, packageInUse) | winget reports the reason instead of a generic failure | Matches cstar.nsi |
| Upgrade tests use the same build, renamed | No second build of cstar is needed; the version shows in the file names, the Apps entry and dpkg | The installed cstar.exe is byte-identical before and after, so the stray files are what prove a real replace |

## Deviations from Plan

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 1 | make-packages.sh changed (not in files_modified) |
| Scope additions | 0 | — |
| Deferred | 2 | CI run; winget submission (10-05, as planned) |

1. **make-packages.sh** refused to package a driver whose version differs from the package's. It now accepts the
   mismatch only for versions ending in `-upgradetest`. Found while building the older set in Task 2.
2. **Not in the plan, but useful:** `FileExtensions` was left out of the manifest (the setup registers no `.cst`
   association), and the manifests were validated against winget's official JSON schemas (network; not part of the
   repo checks).
3. **Tools on this machine:** `nsis` was installed with apt, and the PowerShell image was pulled to parse the scripts.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| `makensis -WX` rejects an output name of `setup.exe` (warning 9000) | Used the real file name; `make dist` already does |
| `make winget` with a hand-placed setup tries to rebuild it (no SDK or llvm-mingw here) | Expected; in CI the setup is fresh. The scripts were verified directly |

## Next Phase Readiness

**Ready:**
- 10-04 (signing) signs the same setup.
- 10-05 runs `make winget` with the real release URL, attaches the files and opens the winget-pkgs pull request.

**Concerns:**
- Three plans of CI evidence are outstanding (10-01, 10-02, 10-03).
- Whether windows-2025 has winget, and whether `Repair-WinGetPackageManager` works there, is unknown until a run.
- `winget validate` may treat warnings as a non-zero exit.

**Blockers:** None for planning. Pushing needs your approval and GitHub credentials on this machine.

---
*Phase: 10-installers-release, Plan: 03*
*Completed: 2026-12-14*
