---
phase: 16-tcp-sockets
plan: 02
subsystem: runtime
tags: [tcp, winsock, windows, ci, harness]

requires:
  - phase: 16-01
    provides: SPEC §5.11.12, CS_SOCKET/CS_LISTENER behind cs_os_net_* (Winsock written, cross-compiled), the tcp cases, tests/tcp/peer.py
provides:
  - tcp_winsock and tcp_localhost_win checks in the Windows harness (16 end-to-end checks)
  - The Winsock code run on real Windows (CI run 50658706763): 484 of 485 cases, every end-to-end check
  - Windows send() that waits and times out on a full peer (64 KiB calls)
  - SPEC §10 note on Windows' ~2 s refused connect and the localhost fallback
  - Off-plan: clang 18's AVX10 warning silenced in the driver and make (clang_avx10_quiet, 25 CLI checks)
affects: [17 event loop, 18 HTTP server, publishing 0.4.0]

key-files:
  modified: [tests/run_tests_windows.sh, runtime/cstar_rt_win.c, SPEC.md, src/main.cpp, Makefile, tests/run_tests.sh, CHANGELOG.md, docs/development/building-and-testing.md]

key-decisions:
  - "Winsock send calls are capped at 64 KiB: Winsock accepts a whole non-blocking send while its queue is under SO_SNDBUF, so one big send never waited"
  - "Windows' ~2 s refused connect is documented (SPEC §10), not worked around — Python's create_connection behaves the same"
  - "The push checkpoint after fix round 1 was answered \"next\" → later, as in 10-02 and 13-02; the green Windows run is deferred"

duration: ~2 sessions
started: 2026-12-20T14:49:49Z
completed: 2026-12-21
description: "TCP on Windows: Winsock ran in CI (484/485 + 16/16 end-to-end; linux-install with ::1 green); the one failure, a send() that never timed out, fixed by 64 KiB Winsock calls; the ~2 s refused connect documented in SPEC §10"
type: Summary
about: "cstar"
---

# Phase 16 Plan 02: TCP on Windows — Summary

**The Winsock code ran on real Windows for the first time: 484 of 485 cases and every end-to-end check passed, including
4 MiB each way against Python. The one failure, `send()` not timing out, is fixed in the runtime. Its green CI run waits
on a push.**

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: Windows harness check written | Pass | tcp_winsock (98b4b25), both directions; passed on Windows in run 50658706763 |
| AC-2: Local gates green | Pass | make / make windows sdk 0 warnings; CI=true make test 510/0; smoke 1688/0; docs 374 links / 67 samples |
| AC-3: Real Windows and container runs | Partial | Run 50658706763 (c24687c): linux-install green in all three containers (bi_tcp_ipv6 included); windows-test 484/1 (bi_tcp_errors) + 16/16 end-to-end. Fix d6afe32 not yet run on Windows |
| AC-4: Failures fixed, never loosened | Pass, pending CI | Fixed in the runtime, `.out` unchanged; bi_tcp_errors is the regression case; timing measured (::1 refused 2013 ms, localhost → 127.0.0.1 2033 ms, both < 5 s) and documented in SPEC §10 (8a0aeee). "Next push green" waits on the push |

## Task Commits

| Task | Commit | Description |
|------|--------|-------------|
| Plan | `cb47477` | TCP on Windows plan |
| Task 1 | `98b4b25` | tcp_winsock: cstar.exe ↔ Python, 4 MiB each way |
| (AC-4 aid) | `756df09` | tcp_localhost_win: times the refused ::1 and the localhost fallback into the public CI notice |
| (off-plan) | `d6508d4` | clang 18 AVX10 warning silenced (your "yes, add the fix first") |
| Task 3 | `d6afe32` | Winsock send in 64 KiB calls |
| Task 3 | `8a0aeee` | SPEC §10: refused-connect timing on Windows |

## Deviations from Plan

| Type | Count | Impact |
|------|-------|--------|
| Scope additions | 2 | tcp_localhost_win (the Windows harness prints no per-case times; AC-4 needed one); the AVX10 fix (probable cause of the v0.4.0 tag's failed build) |
| Deferred | 1 | The green CI run of fix round 1 |

**Fix round 1 — bi_tcp_errors on Windows.** Expected `OSError: send() timed out`, got `no error: None`. The case sends a
64 MiB buffer to a peer that never reads. Winsock accepts a whole non-blocking `send()` whenever the bytes it already
holds are under SO_SNDBUF, so the single call (capped then at 1 GiB) succeeded at once. Each call is now at most 64 KiB,
so the limit applies to every call and the send blocks, then times out, as on Linux. The cause is inferred from the
output and known Winsock behaviour; it is confirmed only when the next windows-test run passes.

## Next Phase Readiness

**Ready:** both OSes' socket handles are non-blocking with deadline waits, so Phase 17's event loop can drive them.

**Concerns:**
- d6afe32 is unproven on Windows until phase-16-tcp-sockets is pushed again.
- The Windows send path issues more system calls for big sends (64 KiB each); fine for blocking use, and Phase 17
  will revisit sends with IOCP or WSAPoll anyway.

**Blockers:** none for planning Phase 17.

---
*Phase: 16-tcp-sockets, Plan: 02*
*Completed: 2026-12-21*
