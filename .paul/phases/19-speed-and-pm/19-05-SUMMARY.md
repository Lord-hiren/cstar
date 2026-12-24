---
phase: 19-speed-and-pm
plan: 05
subsystem: cli
tags: [process-manager, supervisor, logs, platform-layer, unbuffered, asan]

requires:
  - phase: 19-speed-and-pm (19-04)
    provides: nothing used directly
provides:
  - "cstar start, stop, restart, delete, list, logs (SPEC §10.1), one supervising cstar process per app"
  - "CSTAR_UNBUFFERED=1: a program's output is written after every print"
  - "platform layer: file locks, detached start, supervised child (Linux run, Windows cross-built only)"
  - "tests/pm/run.sh: ten pm_* checks, run beside the cases"
affects: [19-06 start at boot and the Windows run]

key-files:
  created: [src/manager.h, src/manager.cpp, tests/pm/, docs/guide/processes.md]
  modified: [SPEC.md, runtime/cstar_rt.c, src/main.cpp, src/platform.h, src/platform_posix.cpp, src/platform_win.cpp, Makefile, tests/run_tests.sh, tests/dist/test_linux_packages.sh, docs/guide/cli.md, docs/README.md, README.md, docs/internals/architecture.md, docs/development/building-and-testing.md, CLAUDE.md, CHANGELOG.md]

key-decisions:
  - "an app is running if and only if its supervisor holds the lock file; status files and pids are only shown"
completed: 2026-12-24
---

# Phase 19 Plan 05: The process manager Summary

**`cstar start api.cst 8080` keeps a program running without a terminal, restarts it after a crash and collects its output. Verified on Linux; the Windows code compiles without warnings but has never been run.**

## Acceptance Criteria Results

| Criterion | Status | Evidence (Linux) |
|---|---|---|
| AC-1 start detaches | Pass | pm_detach, pm_names; the guide's example run by hand |
| AC-2 crash restart | Pass | pm_crash, pm_give_up |
| AC-3 stop, restart, delete | Pass | pm_stop, pm_restart, pm_crash (supervisor killed), pm_damaged (delete keeps a foreign file) |
| AC-4 logs at once | Pass | pm_logs, pm_follow (500 000 lines across two rotations, none lost or repeated) |
| AC-5 concurrency | Pass | pm_parallel (12 commands at once), pm_damaged |
| AC-6 nothing else changes | Pass | CI=true make test 551/0 twice (514 cases + 37 checks); smoke 1775/0; docs 411 links, 72 samples; make, make windows sdk 0 warnings; A/B against c7060db: 514 cases, 0 differ (rt_tcp_refused varies under either driver) |

- pm checks 20 times, four runs at once beside the A/B: 200 of 200 pass, no process left.
- ASan/UBSan build of cstar: all ten pass, no report.
- Planted bugs, each caught: no lock test in `list` (pm_crash), no SIGKILL step (pm_stop), stop before compile (pm_restart).
- Checks interrupted at 12 moments (0.3–8 s) and the harness once: no process left, after the fix in deviation 4.

## Task Commits

1. Runtime switch, build_program, platform layer — `1ef4ca4`
2. Supervisor and commands — `7674695`
3. Checks, guide, records — `35cfa40`; cleanup fix — `8379907`

## Deviations from Plan

1. **`cstar_rt_win.c` is unchanged:** the switch lives in shared runtime code.
2. **The pm checks run beside the cases,** not after them, because they mostly wait.
3. **A fault in a check, not in the manager:** pm_parallel counted its own `grep` as a second supervisor (7 of 40 scans with one supervisor). The pattern is now anchored.
4. **Interrupted checks leaked processes** (4 of 12 interrupts): cleanup looked for them once, and one started meanwhile escaped. It now repeats until none is found (0 of 12).
5. **The documented suite size was already stale** (504 cases; there are 514). Corrected.
6. The package test installs `procps` in its containers (`ps`); not run here.

## Deferred / open

- 19-06: start at boot, opt-in; run the commands on Windows.
- Programs cannot react to `stop` (no signal handling in the language).
