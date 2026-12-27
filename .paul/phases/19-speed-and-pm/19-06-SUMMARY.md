---
phase: 19-speed-and-pm
plan: 06
subsystem: cli
tags: [process-manager, boot, systemd, registry, windows, ci]

requires:
  - phase: 19-speed-and-pm (19-05)
    provides: the supervisor, its commands and the platform layer
provides:
  - "cstar enable, disable (SPEC §10.1): enabled apps start with the computer"
  - "one login entry for all apps: systemd user unit with lingering (Linux), Run key (Windows, at logon)"
  - "tests/pm/run_windows.sh: five pm_win_* checks; apps_at_logon in the setup test"
  - "time limits in the Windows suite, so it cannot hang"
affects: [any later work on the process manager, v0.6 close]

key-files:
  created: [tests/pm/run_windows.sh]
  modified: [SPEC.md, src/manager.cpp, src/main.cpp, src/platform.h, src/platform_posix.cpp, src/platform_win.cpp, tools/dist/windows/cstar.nsi, tests/pm/run.sh, tests/pm/flood.cst, tests/run_tests.sh, tests/run_tests_windows.sh, tests/dist/test_windows_setup.ps1, .github/workflows/ci.yml, docs/guide/processes.md, docs/guide/cli.md, docs/README.md, docs/development/building-and-testing.md, CLAUDE.md, CHANGELOG.md]

key-decisions:
  - "app data on Windows lives in %LOCALAPPDATA%\\cstar-state, outside the cache folder that uninstalling removes"
completed: 2026-12-27
---

# Phase 19 Plan 06: Start with the computer, and the Windows run Summary

**`cstar enable <name>` makes an app start with the computer, and the whole process manager now passes its checks on real Windows.**

## Acceptance Criteria Results

| Criterion | Status | Evidence |
|---|---|---|
| AC-1 enable and disable | Pass | pm_boot, pm_boot_errors |
| AC-2 back after a boot (Linux) | Pass | a real systemd user manager restarted for a throwaway user |
| AC-3 works on Windows | Pass | CI run 52063039468 of cd9fe8a: windows-test 514/0 cases, 23 passed / 0 failed / 0 skipped end to end (pm_win_* included); windows-install 16/0 on Server 2022 and 2025 (enable, uninstall) |
| AC-4 nothing else changes | Pass | CI=true make test 553/0; smoke 1775/0; docs 411 links, 72 samples; A/B 514 cases, 0 differ |

- Same CI run: linux, dist and linux-install (Ubuntu 22.04, 24.04, Debian 12: 553/0 and 9/0 each) green; release skipped (no tag).
- Before the push: boot checks 20 times under load, ASan/UBSan 12/12, two planted bugs caught.
- The run is also the first green Windows run of the event loop, the HTTP server, the send-timeout fix and the size-class pages (Phases 16 to 19).

## Task Commits

1. SPEC `80d6fc0`; enable and disable `ad534ec`
2. Windows entry and checks `43fab6f`; retry when deleting an ended program `2710f28`
3. Records `eb54607` (the guide is in `ad534ec`)
4. After the pushes: `5923cd8` (time limits), `6bbfcc4` (race in the follow checks)

## Deviations from Plan

1. **App data moved on Windows:** the uninstaller would have deleted it with the run cache.
2. **Three pushes instead of one.** Both failures were in the checks; no manager code changed after the first push.
   - Run 51736290759: windows-test hung until the job limit. Probable cause, not confirmed (no log): pm_win_follow waited for its own follower. Limits added: 120 s a cstar.exe, 5 min the pm_win_* checks, 15 min the CI step.
   - Run 52060367186: pm_win_follow missed the first lines, because PowerShell started the follower after a rotation had deleted them. The flood now waits for the follower, on Linux too.
3. **Files beyond the plan's list:** ci.yml, tests/pm/flood.cst, docs/README.md.

## Deferred / open

- Programs cannot react to `stop` (no signal handling in the language).
- On Windows apps start at logon, not before (by design).
- ptrlist stays at 0.85× (kernel) / 0.78× (wall) of Node.js: left to a later speed plan; Phase 19 closed with this plan.
