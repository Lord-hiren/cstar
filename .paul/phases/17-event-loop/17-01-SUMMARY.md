---
phase: 17-event-loop
plan: 01
subsystem: runtime
tags: [event-loop, epoll, wsapoll, timers, sockets, callbacks]

requires:
  - phase: 16-tcp-sockets
    provides: CS_SOCKET/CS_LISTENER objects, cs_os_net_* (non-blocking handles), OS-neutral OSError texts
provides:
  - SPEC §5.11.13 event loop (after, every, run_loop, stop_loop; on_accept, on_data, on_error, write, end, pending; timer)
  - Linux loop on epoll, Windows loop on WSAPoll (cross-compiled, not yet run)
  - loop_python harness check (Linux) and loop_winsock (Windows harness)
affects: [17-02 Windows parity, 18 HTTP server]

tech-stack:
  added: [epoll (Linux), WSAPoll (Winsock)]
  patterns:
    - "cs_loop_ent registry reached through sock.le; a (due, seq) min-heap of CS_TIMER objects; both marked by cs_loop_mark"
    - "released entries go to a graveyard freed after the turn (a ready list may still name them)"
    - "run_loop has a C setjmp handler that clears the running flag and rethrows"

key-files:
  created: [tests/loop/server.cst, tests/loop/clients.py, tests/cases/bi_loop_*.cst, tests/cases/gc_loop.cst, tests/cases/rt_loop_uncaught.cst, tests/cases/err_loop_arity.cst, tests/cases/imp_loop_builtin.cst, tests/cases/lib/loopuse.cst]
  modified: [SPEC.md, runtime/cstar_rt.c, runtime/cstar_rt.h, runtime/cstar_rt_win.c, src/builtins.h, src/semantic.cpp, src/codegen.cpp, editors/vscode/src/extension.js, editors/vscode/test/smoke.js, tests/run_tests.sh, tests/run_tests_windows.sh]

key-decisions:
  - "Callback argument errors say 'callable', not 'function' (as sorted(key=)): any callable value is accepted"
  - "A listener has no on_error: an accept failure raises from run_loop and the listener stays open"
  - "end() on a closed socket does nothing (like close())"
  - "WSAPoll's array is rebuilt on every wait (no kernel set to keep in step)"

patterns-established:
  - "Blocking calls refuse to run on loop-watched objects (recv/accept watched, send/shutdown with queued data)"
  - "Loop reads take at most 64 KiB per event, accepts at most 16, so one busy socket cannot starve the rest"

duration: ~4h (across a context compaction)
started: 2026-12-21T04:30:00Z
completed: 2026-12-21T08:35:00Z
description: "Node-style event loop for cstar: callbacks on sockets and listeners, after/every timers, run_loop/stop_loop, on epoll (Linux) and WSAPoll (Windows, cross-compiled)"
type: Summary
about: "cstar"
---

# Phase 17 Plan 01: Event loop (SPEC §5.11.13, Linux) Summary

**One cstar program now serves many sockets without blocking: `on_accept`/`on_data`/`on_error`, a never-waiting
`write()` with `end()`/`pending`, `after`/`every` timers and `run_loop()`/`stop_loop()`, on epoll; the WSAPoll
half compiles warning-free and waits for its first Windows run.**

## Performance

| Metric | Value |
|--------|-------|
| Duration | ~4 h |
| Tasks | 3 completed (+ one AC-2 top-up commit) |
| Files modified | 45 (2 400+ lines added) |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: SPEC §5.11.13 settles the loop's behaviour | Pass | All rules and exact texts; the example runs under check_docs. Wording: `must be callable or None` instead of the plan's `function or None` (see Deviations) |
| AC-2: The loop works on Linux | Pass (one size reduced) | 8 new cases + loop_python (`50 ok`, 3 276 800 bytes, ~1.4 s). GC: 1 000 000 timer create/cancel cycles and flat memory as planned; connections are 2 000 echo rounds instead of 100 000 connect/close cycles (see Deviations) |
| AC-3: Nothing else changes and Windows still builds | Pass | 519/0 under CI=true, every old `.out` unchanged; `make windows sdk` 0 warnings; runtime `-Wall -Wextra` clean for both OSes; smoke 1744/0; check_docs links 375/0, samples 69/0; 91 builtins in every quoted place |

## Accomplishments

- SPEC §5.11.13 plus compiler wiring: four shadowable builtins, arity checked at compile time, one direct
  `cs_builtin_*` call each; an imported module's calls stay the builtins (imp_loop_builtin).
- The runtime loop: entries hung off `sock.le` (the socket object does not grow), a timer min-heap with a per-turn
  creation limit (timers made during a turn run in a later one), `write()` sends what the OS takes now
  (`cs_os_net_send_some`, 64 KiB Winsock chunks) and queues the rest, and loop errors go to `on_error` after the
  socket is closed, otherwise out of `run_loop()`.
- Tests that prove it: echo with three in-process clients, timer order/cancel/every/stop_loop/run-again, a 4 MiB
  write to a slow reader, every error text, an uncaught callback error, GC (2 000 echo rounds, 20 000 fired and
  1 000 000 cancelled timers), and 50 concurrent Python clients. A planted reversed timer order fails bi_loop_timers.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Task 1: SPEC, compiler, editor, docs | `e1b9d92` | feat | §5.11.13, builtins.h/semantic/codegen, extension + grammar + smoke (1744), guides, 87 → 91, CHANGELOG |
| Task 2: runtime | `d316c15` | feat | loop core, epoll layer, WSAPoll layer, socket/listener methods, timer type |
| Task 3: cases and harness | `937ee9a` | test | 8 cases + fixture, loop_python, loop_winsock, counts (26 CLI checks, 519) |
| AC-2 top-up | `73cd62a` | test | gc_loop also makes and cancels 1 000 000 timers |

Plan metadata: `d33576a` (plan), `7483c36` (state after APPLY).

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `SPEC.md` | Modified | §5.11.13 (new), §3.5 count, §5.11 lists, arity/named-argument tables, §10 WSAPoll note |
| `runtime/cstar_rt.c` | Modified | CS_TIMER everywhere a type is listed; loop core; epoll; watched/pending checks |
| `runtime/cstar_rt.h` | Modified | CS_TIMER tag, `tmr` payload, `sock.le`, builtin declarations |
| `runtime/cstar_rt_win.c` | Modified | `cs_os_net_send_some`, `cs_os_loop_set` (no-op), `cs_os_loop_wait` (WSAPoll) |
| `src/builtins.h`, `src/semantic.cpp`, `src/codegen.cpp` | Modified | shadowable names, arity, emitted calls |
| `editors/vscode/*` | Modified | BUILTIN_DOCS ×4, METHOD_DOCS (on_data, on_error, on_accept, end, cancel, socket write), grammar, smoke section |
| `tests/cases/*loop*`, `tests/cases/lib/loopuse.cst` | Created | the eight cases and the import fixture |
| `tests/loop/server.cst`, `tests/loop/clients.py` | Created | loop_python / loop_winsock |
| `tests/run_tests.sh`, `tests/run_tests_windows.sh` | Modified | the two new checks |
| docs (README, guides, building-and-testing, editor-extension, CHANGELOG, CLAUDE.md) | Modified | event-loop section, counts |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| `callable or None` in the callback TypeError | Any callable is accepted (functions, closures, bound methods), as `sorted(key=)` | SPEC text, tests and editor docs use it |
| Listener accept errors raise from `run_loop()`, listener stays open | A listener has no `on_error`; closing it would stop a server over one failed accept | SPEC §5.11.13 |
| `end()` on a closed socket does nothing | Same as `close()`; lets callbacks end without checking | SPEC and bi_loop_errors |
| WSAPoll array rebuilt on every wait | Simpler than tracking changes; O(watched) per turn | Revisit if 17-02 or Phase 18 measures a cost |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 2 | SPEC example and a forward-declaration order; no behaviour change |
| Scope additions | 1 | loop_winsock in the Windows harness |
| Reduced | 1 | 2 000 echo rounds instead of 100 000 connect/close cycles |

**Total impact:** small; the Windows check makes the first Windows run more thorough.

### Auto-fixed Issues

**1. The SPEC example didn't parse.** It used `def` and `b'…'`; cstar declares functions as `name(params):` and
displays bytes as `b"…"`. Rewritten; check_docs runs it (`b"ping"` / `done`).

**2. Forward declarations of `cs_lp_*` sat after their first use** (`cs_net_attr`); moved next to `cs_loop_mark`'s.

### Scope addition

`loop_winsock` (run_tests_windows.sh) runs the loop_python check through cstar.exe: the only test that drives WSAPoll
with many sockets at once. Not in the plan (which left Windows checks to 17-02).

### Reduced

100 000 connect/close cycles on loopback would run out of ephemeral ports (TIME_WAIT keeps about 28 000 busy), so
gc_loop does 2 000 full echo rounds with a handle-count bound, as gc_tcp does with 3 000.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| Test programs at first used Python features cstar lacks (lambdas, list comprehensions, `//`, `bytes.join`, `startswith`, `list.count`, the reserved name `round`) | Rewritten in cstar's own forms; no language change |
| `run_loop(timeout=1)` reports both the named-argument and the arity error | Same as `args(x=1)` today; kept for consistency |

## Next Phase Readiness

**Ready:**
- 17-02 (Windows parity + CI): every loop case and loop_winsock run in windows-test on the next push.
- Phase 18 (HTTP server) can build on `on_accept`/`on_data`/`write`/`end`.

**Concerns:**
- The WSAPoll code has never run. Known WSAPoll quirks to watch: a refused non-blocking connect is not reported
  through POLLERR on older Windows (not used here: connects stay blocking), and POLLHUP/POLLNVAL handling.
- One loop per program, single-threaded; IOCP is a possible later backend behind the same `cs_os_loop_*` layer.

**Blockers:**
- None for planning 17-02; its proof needs a push (yours).

---
*Phase: 17-event-loop, Plan: 01*
*Completed: 2026-12-21*
