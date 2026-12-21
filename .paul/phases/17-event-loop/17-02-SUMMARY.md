---
phase: 17-event-loop
plan: 02
subsystem: runtime
tags: [event-loop, wsapoll, epoll, windows, ci]

requires:
  - phase: 17-event-loop
    provides: 17-01's loop (epoll + WSAPoll layer, loop cases, loop_winsock)
provides:
  - a failing OS wait raises `OSError: run_loop() failed: <reason>` on both OSes (SPEC §5.11.13)
  - local gates green for the Windows half; the real-Windows proof waits on a push
affects: [18 HTTP server]

key-files:
  modified: [SPEC.md, runtime/cstar_rt.c, runtime/cstar_rt_win.c, CHANGELOG.md]

key-decisions:
  - "A failed wait raises from run_loop (EINTR/WSAEINTR retried); what is watched stays watched"
  - "Push checkpoint answered 'next' → later: AC-3/AC-4 open, as in 13-02 and 16-02"

duration: ~20min
completed: 2026-12-21T09:05:00Z
description: "Event loop on Windows, local half: a failing epoll/WSAPoll wait raises instead of spinning; the CI run on real Windows is deferred to your next push"
type: Summary
about: "cstar"
---

# Phase 17 Plan 02: Event loop on Windows Summary

**`run_loop()` can no longer hang at 100 % CPU when the OS wait fails: it raises `OSError: run_loop() failed:
<reason>`. Every local gate is green; the WSAPoll loop's first real-Windows run waits on your push.**

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: A failed wait raises, on both OSes | Pass | SPEC §5.11.13 first (rule + error list); epoll and WSAPoll layers return a CS_NET_* failure, `cs_lp_turn` raises it; EINTR/WSAEINTR retried. Fault injection (epoll_wait forced to EBADF): `caught OSError: run_loop() failed: error 9` on both calls, then `run_loop()` returns at once after `close()`; injection removed |
| AC-2: Locally verifiable parts green | Pass | make and make windows sdk 0 warnings; runtime -Wall -Wextra 0 warnings with clang and llvm-mingw; CI=true make test 519/0 (existing outputs unchanged); smoke 1744/0; check_docs links 375/0, samples 69/0; `bash -n tests/run_tests_windows.sh` ok |
| AC-3: Real Windows and container runs | Open | Push checkpoint answered "next" → later (project convention). Needs `git push origin phase-16-tcp-sockets phase-17-event-loop` |
| AC-4: Failures fixed, never loosened | Open | Depends on AC-3's run |

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Task 1: wait failures raise | `126f73d` | fix | SPEC §5.11.13, both OS layers, CHANGELOG |
| Task 2: local gates | (no files) | — | all gates green; state `db69267` |
| Checkpoint: push | — | — | deferred ("next") |
| Task 3: fix round | — | — | not reached |

Plan metadata: `9f31033` (plan).

## Deviations from Plan

- No regression case for the new error: the kernel's wait cannot be made to fail from a program. Verified by
  fault injection instead, as the plan allowed.
- building-and-testing.md needed no change: 17-01 had already listed loop_winsock.

## Next Phase Readiness

**Ready:** Phase 18 (HTTP server API) can build on `on_accept`/`on_data`/`write`/`end` and timers.

**Concerns:** The WSAPoll layer and the Phase 16 send-timeout fix (d6afe32) have never run on Windows. The next
push must show windows-test green on every `*loop*` case, bi_tcp_errors, loop_winsock and tcp_winsock; failures
then get a fix round with regression cases.

**Blockers:** None for planning Phase 18.

---
*Phase: 17-event-loop, Plan: 02*
*Completed: 2026-12-21*
