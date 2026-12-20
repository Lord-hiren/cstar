---
phase: 16-tcp-sockets
plan: 01
subsystem: runtime
tags: [tcp, sockets, ipv6, getaddrinfo, poll, winsock, builtins]

requires:
  - phase: 14-memory
    provides: the `process` heap-object pattern (collector-closed handle, check order, display/identity), `buffer`
  - phase: 15-json
    provides: shadowable-builtin wiring (builtins.h list, linker `__csb_` marking, editor SHADOWABLE_BUILTINS)
provides:
  - SPEC §5.11.12 — tcp_connect/tcp_listen, the socket and listener values, every error text
  - CS_SOCKET / CS_LISTENER heap kinds behind cs_os_net_* (POSIX in cstar_rt.c, Winsock in cstar_rt_win.c)
  - 7 test cases + the tcp_python harness check; 87 builtins in editor and guides
affects: [16-02 Windows parity, 17 event loop, 18 HTTP server]

tech-stack:
  added: [ws2_32 (Windows programs link it; a system DLL)]
  patterns:
    - "Sockets are non-blocking at the OS level; every blocking call is op → EAGAIN → poll/select with a deadline → retry, so a timeout bounds it and Phase 17 can drive the same handles"
    - "Network failures map to a fixed OS-neutral reason list (CS_NET_*); only `error <code>` carries an OS number"

key-files:
  created: [tests/tcp/peer.py, tests/tcp/client.cst, tests/tcp/server.cst, tests/cases/bi_tcp_*.cst, tests/cases/gc_tcp.cst, tests/cases/imp_tcp_builtin.cst, tests/cases/lib/tcpuse.cst, tests/cases/rt_tcp_refused.cst, tests/cases/err_tcp_arity.cst]
  modified: [SPEC.md, runtime/cstar_rt.c, runtime/cstar_rt.h, runtime/cstar_rt_win.c, src/builtins.h, src/semantic.cpp, src/codegen.cpp, src/platform_win.cpp, tests/run_tests.sh, editors/vscode/*, docs/guide/*, README.md, CLAUDE.md]

key-decisions:
  - "Fallback reason is `error <code>` (OS number), every other reason text identical on both OSes"
  - "IPV6_V6ONLY always set: an IPv6 listener behaves the same on Linux and Windows"
  - "Addresses stored binary in the object (cs_netaddr, no extra allocation); attributes format them on demand"
  - "A NUL in a host name ends the error message there (SPEC sentence), as in every printf-built runtime message"

patterns-established:
  - "Blocking waits never allocate in the GC; results are copied into GC memory after the OS call returns"

duration: ~30min
started: 2026-12-20T11:32:00+05:30
completed: 2026-12-20T12:00:00+05:30
description: "TCP sockets: tcp_connect/tcp_listen return socket/listener objects (blocking, timeouts, IPv4+IPv6, DNS) on Linux, Winsock written and cross-compiled; SPEC §5.11.12; 87 builtins"
type: Summary
about: "cstar"
---

# Phase 16 Plan 01: TCP sockets (SPEC §5.11.12, Linux) Summary

**`tcp_connect(host, port[, timeout])` → `socket` and `tcp_listen(host, port[, backlog])` → `listener`, blocking with
optional timeouts, IPv4 and IPv6 with host names, every failure an OS-neutral OSError; Linux tested end to end
(including 4 MiB each way against Python's socket module), the Winsock side written and cross-compiled with 0
warnings.**

## Performance

| Metric | Value |
|--------|-------|
| Duration | ~30 min |
| Tasks | 3 of 3 completed |
| Files | 42 changed (+2532 / −41), excluding .paul |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: SPEC first | Pass | §5.11.12 added before code (d241bba); only one heading added (heading diff); counts in §1, §3.5, §5.11.1, the §9 arity table, the §6.10 OSError row, §10 Windows note, §13 pointer; CHANGELOG |
| AC-2: Loopback on Linux | Pass | bi_tcp_loopback (v4, text/bytes/buffer, 1 MB message, shutdown → b"", attributes, display, identity, unhashable), bi_tcp_ipv6 (::1, "::", IPv6-only), "localhost"; tcp_python: 4 MiB both directions intact |
| AC-3: Errors and timeouts | Pass | bi_tcp_errors: 70 checks — every type/value text, unresolvable hosts, refused (v4 and v6), address in use, recv/accept/send timeouts, reset on recv and send, method arity, unknown method/attribute, use after close; rt_tcp_refused (file:line, exit 1); err_tcp_arity (6 compile errors); no SIGPIPE (MSG_NOSIGNAL; the send-after-reset check survives) |
| AC-4: Resources and GC | Pass | gc_tcp: 3 000 listeners + 3 000 pairs dropped unclosed, handle count bounded, RSS flat; a planted missing close showed "handles grew by 8703". A/B 478 pre-existing cases vs 938a727: 0 differences |
| AC-5: Windows written, editor/docs | Pass (build half) | runtime `-Wall -Wextra` with llvm-mingw: 0 warnings; `make windows sdk` 0 warnings; bi_tcp_loopback's gen.c links to a Windows .exe with -lws2_32. Not run (no Windows here) — 16-02. Editor/grammar/smoke (1688/0), guides, README at 87 |

## Verification Results

```
make                         0 warnings
CI=true make test            passed: 509 failed: 0   (485 cases + 24 checks; tcp_python PASS)
node editors/vscode/test/smoke.js   1688 passed, 0 failed
python3 tests/check_docs.py  374 links, 67 samples passed (new TCP sample runs)
A/B (478 pre-existing cases, old 938a727 vs new)   0 differences in stdout, stderr, exit
5 repeated runs of every new case                  byte-identical
```

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Plan | `e31ea9e` | docs | 16-01 plan |
| Task 1: SPEC §5.11.12 + CHANGELOG | `d241bba` | spec | API, errors, display, GC rule, deviations, 87 builtins |
| Task 2: runtime, compiler, tests | `291fd49` | feat | CS_SOCKET/CS_LISTENER, cs_os_net_* (POSIX + Winsock), wiring, 7 cases, tcp_python, CLAUDE.md 24 checks |
| Task 2 (SPEC fix found by a test) | `c8cf5d5` | spec | NUL in a host name ends the message |
| Task 3: editor and docs | `2e9acda` | docs | BUILTIN_DOCS, METHOD_DOCS, grammar, smoke, guides, test docs |
| Apply | `8814aaa` | docs | apply complete |

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `SPEC.md` | Modified | §5.11.12 (new), counts and tables |
| `runtime/cstar_rt.h` | Modified | CS_SOCKET, CS_LISTENER, `cs_netaddr`, `as.sock`, prototypes, truthiness |
| `runtime/cstar_rt.c` | Modified | POSIX cs_os_net_* (non-blocking + poll, MSG_NOSIGNAL, CLOEXEC, SO_REUSEADDR, V6ONLY); shared builtins/methods/attributes; every CS_PROCESS site extended |
| `runtime/cstar_rt_win.c` | Modified | Winsock cs_os_net_* (lazy WSAStartup, FIONBIO, select, GetAddrInfoW, SO_EXCLUSIVEADDRUSE, no inheritance) |
| `src/builtins.h`, `src/semantic.cpp`, `src/codegen.cpp` | Modified | shadowable names, arity texts, calls (`cs_missing()` for an omitted third argument) |
| `src/platform_win.cpp` | Modified | programs link `-lws2_32` |
| `tests/cases/{bi_tcp_loopback,bi_tcp_ipv6,bi_tcp_errors,gc_tcp,imp_tcp_builtin,rt_tcp_refused,err_tcp_arity}.*`, `lib/tcpuse.cst` | Created | cases |
| `tests/tcp/{peer.py,client.cst,server.cst}`, `tests/run_tests.sh` | Created/Modified | tcp_python check (24 checks) |
| `editors/vscode/*` | Modified | docs, methods, grammar, smoke section |
| `docs/guide/{builtins,quick-reference,language-tour}.md`, `docs/README.md`, `README.md`, `docs/development/building-and-testing.md`, `CLAUDE.md`, `CHANGELOG.md` | Modified | 87 builtins, TCP section with a runnable sample, 509 checks |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 2 | SPEC sentence (NUL), accept4 replaced |
| Changed approach | 5 | Same coverage or stronger |
| Deferred | 1 | Windows runs → 16-02 (planned) |

**Total impact:** no scope creep; every AC met.

### Details

1. **Fallback reason text.** The plan sketched `<op>() failed: <errno text>`; the SPEC instead fixes ten OS-neutral
   reasons and `error <code>` for the rest, so outputs stay identical across OSes (the OS wording would differ).
2. **NUL in a host name** (found by bi_tcp_errors): printf-built messages stop at the NUL. SPEC now says so (c8cf5d5)
   rather than adding a length-aware raise path for one edge case.
3. **accept4 → accept + fcntl**: the runtime is compiled with `_POSIX_C_SOURCE`, which hides accept4; the program is
   single-threaded, so setting CLOEXEC afterwards has no race.
4. **gc_tcp** drops 3 000 listeners + 3 000 pairs (not 5 000 + 5 000) and measures the open-handle count
   (tests/cases/lib/proctest.h) instead of relying on `ulimit -n 1024`: independent of CI limits, and proven by a
   planted leak.
5. **bi_tcp_shadow** folded into imp_tcp_builtin (module call + entry functions + parameter + local of both names).
6. **recv(n)** reads at most 1 MiB per call (a reused scratch), within SPEC's "1 to n bytes".
7. **Connect timeout** checked by hand on Linux only (a full backlog drops SYNs → `cannot connect to …: timed out`):
   Windows refuses instead, so no single expected output exists for a case.

### Checks the plan asked to decide

- **::1 in containers:** a default Docker 29 `ubuntu:22.04` container has `::1` on lo (`disable_ipv6 = 0`), so
  bi_tcp_ipv6 is an ordinary case. Residual risk: GitHub's `container:` network in linux-install — if it fails there,
  move IPv6 to a harness check (16-02).
- **DNS failure without network:** glibc rejects `a..b` and `no such host` at once, also with `--network none`
  (`.invalid` and `999.999.999.999` go to the resolver, so they are not used). The case uses those plus `""` and a NUL.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| bi_tcp_errors' accept-timeout check accepted a queued connection | separate `quiet` listener; the queued one is accepted and closed at setup |
| Two ephemeral ports could compare equal after close/reuse | the "gone" port is taken while the busy listener is open |
| gen.c of bi_tcp_errors/gc_tcp warns under `-Wall` | pre-existing deferred items (native-int lane `cs_nl_*`, known issue 12 `cs_ng_ok_*`); not caused by this plan |

## Next Phase Readiness

**Ready:**
- 16-02: run the Winsock code — the Windows harness already runs every case through the SDK; add tcp_python to
  `tests/run_tests_windows.sh`; push for CI (windows-test, linux-install containers for ::1)
- Phase 17: handles are already non-blocking with every wait in one helper (`cs_net_wait`), the natural hook for a loop

**Concerns:**
- Windows: a refused loopback connect takes ~2 s (SYN retries), so `localhost` to an IPv4-only listener tries ::1
  first and waits; bi_tcp_loopback does this once — may need a faster path or a test change in 16-02
- WSAPoll avoided (misses failed connects on older Windows 10); select is limited to one socket per wait, fine now,
  not for Phase 17's loop (IOCP or WSAPoll there)

**Blockers:** None (pushing remains your decision)

---
*Phase: 16-tcp-sockets, Plan: 01*
*Completed: 2026-12-20*
