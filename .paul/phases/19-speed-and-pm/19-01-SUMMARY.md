---
phase: 19-speed-and-pm
plan: 01
subsystem: benchmarks
tags: [benchmark, nodejs, http, load-generator, epoll, hpcbench, wordfreq, ptrlist, perf, baseline]

requires:
  - phase: 18-http-server
    provides: http_app (routes, req.params, req.json(), tuple replies, app.close(), app.port) that the cstar server uses
  - phase: 15-json
    provides: json_text, whose ", "/": " separators the byte check derives
provides:
  - "bench/tools/httpload.c: keep-alive HTTP/1.1 load generator; checks status, body (byte for byte) and Content-Type of every reply; p50/p90/p99/max from a fixed histogram; epoll on Linux, poll elsewhere, WSAPoll on Windows"
  - "bash bench/run-server.sh [ROUNDS]: cstar http_app vs Node.js http in three scenarios, byte check first, pinned, interleaved; prints only"
  - "tools/hpcbench: a js kind (node, skipped with a note when missing), ptrlist.js, the wordfreq workload, per-process wall/CPU/peak RSS from wait4, vs js ratios"
  - "docs/performance/vs-node.md: the Phase 19 baseline and the ranked gaps"
affects: [19 speed plans, 19 process manager, docs/performance]

tech-stack:
  added: []
  patterns:
    - "each server is checked against its own exact bytes, derived from one value per scenario; JSON values must also be equal across servers"
    - "benchmark runners only print; recording is copying tables into a dated doc section"
    - "a runner stops what it starts in finally blocks; stop() never fails, the exit check runs only on the normal path"

key-files:
  created:
    - bench/tools/httpload.c
    - bench/server/hello.cst, bench/server/hello.js, bench/server/run.py
    - bench/run-server.sh
    - tools/hpcbench/ptrlist.js, tools/hpcbench/wordfreq.cst, tools/hpcbench/wordfreq.js
    - docs/performance/vs-node.md
  modified:
    - tools/hpcbench/run.py, tools/hpcbench/README.md
    - docs/development/benchmarking.md, docs/performance/README.md
    - CHANGELOG.md

key-decisions:
  - "httpload takes generic options (--method/--path/--body/--expect-body|--expect-file/--expect-type) instead of --scenario"
  - "JSON bodies are not byte-identical across servers (json_text spaced, JSON.stringify compact); each server's exact bytes are checked plus value equality"
  - "httpload waits with epoll on Linux (sockets registered once)"
  - "ptrlist.js uses a constructor that sets both fields (the strongest idiomatic rival)"
  - "the hpcbench README no longer suggests --write (it would replace the recorded RESULTS.md)"

patterns-established:
  - "Node.js comparisons live in docs/performance/vs-node.md; later plans add dated sections, never edit the recorded numbers"

duration: ~40min
started: 2026-12-22T08:27:36Z
completed: 2026-12-22T09:10:00Z
description: "Benchmarks against Node.js: own load generator, cstar vs Node http server (cstar 1.54–1.90× faster), ptrlist and wordfreq vs Node (0.62–0.73× and 0.19–0.26×), with profiles of the gaps"
type: Summary
about: "cstar"
---

# Phase 19 Plan 01: Benchmarks against Node.js Summary

**cstar now has a repeatable comparison with Node.js. Its HTTP server is already 1.54–1.90× faster than Node's `http` module on one core, with a seventh of the memory. Object-heavy code (`ptrlist`, 0.62–0.73×) and text-and-map code (`wordfreq`, 0.19–0.26×) are behind, and profiles show why.**

## Performance

| Metric | Value |
|--------|-------|
| Duration | about 40 min (plan commit 08:27Z → this summary 09:10Z) |
| Started | 2026-12-22T08:27:36Z |
| Completed | 2026-12-22T09:10:00Z |
| Tasks | 3 completed |
| Files | 9 created, 5 modified (1 836 lines added, 50 removed outside .paul) |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: A load generator that measures and checks | Pass (drift) | Keep-alive, one request in flight per connection, full HTTP/1.1 reply parsing (chunked = error), status + exact body + optional Content-Type checked, one result line from a histogram, exit 1 on any error, 0 warnings with clang and llvm-mingw. Generic options instead of `--scenario` (see Deviations) |
| AC-2: cstar and Node.js serve the same replies | Pass (deviation) | Same status and Content-Type; `plain` bodies byte-identical; JSON bodies differ only in spaces, so each server's exact bytes are checked and both must decode to the same value. Header sets match apart from Date/Connection/Keep-Alive (Node's) and Content-Length. Both exit on GET /stop |
| AC-3: A reproducible server comparison | Pass | Builds both, fails clearly without node, pins server/httpload to CPU 0/1 (note when unpinned), 10 000 warm-up + 200 000 timed requests at 50 connections, rotating order; best/median req/s, median p99, ratio (plus server CPU % and peak RSS); stops every server on success, failure, Ctrl-C and SIGTERM (Python finally/signal handling instead of a bash trap); prints only |
| AC-4: Object- and text-heavy programs against Node.js | Pass | js kind, skipped with a note when node is missing; ptrlist js checksum = pen = c (2999997000000); wordfreq pen = js (3433582079015), asserted every round; wall, CPU and peak RSS per process; existing workloads, checksums and ratio columns unchanged |
| AC-5: Today's numbers recorded where later plans can compare | Pass | vs-node.md states machine, OS, clang, Node version and method, the server, ptrlist and wordfreq tables, peak RSS and a ranked gaps list with profiles. Linked from docs/performance/README.md. benchmarking.md lists run-server.sh and httpload, and lists the js kind after a fix made during UNIFY (5756994). check_docs passes |

## Verification Results

- **httpload:** `clang -std=c11 -O2 -Wall -Wextra` gives 0 warnings for the epoll path and for the poll path (`-U__linux__`), and llvm-mingw `-lws2_32` gives 0 warnings. Fault checks pass on both Linux paths: a wrong body or type exits 1, `/crlf` and a 200 KB body through `--expect-file` exit 0, POST echo exits 0, a 404 exits 1, no server exits 1, an HTTP/1.0 server that closes connections exits 1, and a silent listener stalls after `--timeout`.
- **Planted bug:** one byte changed in hello.js's plain body → `FAIL: node plain: body b'Hello, World?', expected b'Hello, World!'`, exit 1.
- **`bash bench/run-server.sh 5`:** exit 0 and no process left. SIGINT and SIGTERM in the middle of a run → exit 1 with `FAIL: interrupted` / `FAIL: terminated`, no process left and no temp folder left.
- **`python3 tools/hpcbench/run.py`:** exit 0, all 7 workloads' checksums identical across variants. The no-node path was checked separately: the js variants were dropped with a note.
- **`make`:** nothing to rebuild. **`CI=true make test`:** 531 passed, 0 failed. **Smoke test:** 1775/0. **`check_docs.py`:** links 384/0, samples 72/0.
- **Recorded files:** `git status` showed no change to `tools/hpcbench/RESULTS.md` or `bench/results/` after the runs.

## Recorded baseline (docs/performance/vs-node.md)

| Comparison | cstar vs Node.js (above 1× = cstar faster) |
|---|---:|
| wordfreq, kernel | 0.19× |
| wordfreq, whole process | 0.26× |
| ptrlist, whole process | 0.62× |
| ptrlist, kernel | 0.73× |
| HTTP plain / json / echo (median req/s) | 1.54× / 1.56× / 1.90× |

Memory: server 12 MB vs 88 MB; wordfreq 83 MB vs 149 MB; ptrlist 366 MB vs 179 MB.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Task 1: httpload | `e95617f` | feat | bench/tools/httpload.c |
| Task 2: server pair + runner | `7212bbb` | feat | hello.cst/.js, run.py, run-server.sh, benchmarking.md section; httpload epoll |
| Task 3: hpcbench js + wordfreq + baseline | `e7ffc0c` | feat | run.py js kind/columns, ptrlist.js, wordfreq.cst/.js, vs-node.md, README/CHANGELOG |
| UNIFY fix: AC-5 gap | `5756994` | docs | benchmarking.md: the hpcbench js kind |

Plan metadata: `63801d2` (plan), `00db6a1` (state after APPLY; ledger times corrected), plus the unify commit.

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `bench/tools/httpload.c` | Created (796) | Load generator with per-reply checks and latency histogram |
| `bench/server/hello.cst` | Created (26) | cstar server: /plain, /json, POST /echo/<id>, /stop |
| `bench/server/hello.js` | Created (49) | Node.js server, node:http only, same routes |
| `bench/server/run.py` | Created (367) | Builds, byte-checks, runs rounds, prints tables |
| `bench/run-server.sh` | Created (9) | Entry point (wrapper) |
| `tools/hpcbench/run.py` | Modified | js kind, wait4 measurements, wall/RSS columns, vs js ratios |
| `tools/hpcbench/ptrlist.js` | Created (48) | Node variant of ptrlist |
| `tools/hpcbench/wordfreq.cst` / `.js` | Created (88/83) | Text-and-map workload, both languages |
| `tools/hpcbench/README.md` | Modified | js kind, wordfreq, columns; no `--write` in the example |
| `docs/performance/vs-node.md` | Created (164) | The Phase 19 baseline and the ranked gaps |
| `docs/performance/README.md` | Modified | Link: current baseline for Phase 19 |
| `docs/development/benchmarking.md` | Modified | run-server.sh, httpload, hpcbench js sections |
| `CHANGELOG.md` | Modified | Unreleased → Added: benchmarks against Node.js |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| Check each server's own exact bytes plus JSON value equality | Byte-identical JSON would need non-idiomatic code in one language (json_text has no separator option; JSON.stringify has no spaced form) | AC-2 holds in substance; replies differ in whitespace and Node's 84 bytes of extra headers, documented in vs-node.md |
| httpload with generic options | The expected bytes differ per server, so fixed scenarios would hard-code one server's output | The runner owns the scenarios; httpload is reusable for any endpoint |
| epoll in httpload on Linux | poll() re-registers all 50 sockets on every wait; an A/B showed equal throughput within noise and lower max latency | The load generator stays cheaper than the servers (they ran at 95–99% CPU) |
| ptrlist.js with a constructor | Idiomatic JS and V8's best case: compare against the strong rival | The 0.73× kernel gap is against an optimised rival |
| hpcbench README drops `--write` from the example | `--write` would replace the recorded RESULTS.md, which is a historical record | Fewer accidental overwrites |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Interface drift | 2 | httpload options; AC-2's byte identity replaced by per-server bytes + value equality |
| Scope additions | 3 | `--expect-file`; epoll path; server CPU % and peak RSS columns in run-server output |
| Auto-fixed | 3 | Found and fixed during APPLY/UNIFY |
| Deferred | 4 | Logged in STATE.md |

**Total impact:** the plan's intent is met in full. The two drifts follow from the servers' JSON writers, and the additions make the numbers easier to trust.

### Auto-fixed Issues

**1. httpload scan offset after a complete head**
- **Found during:** Task 1
- **Issue:** with the head complete but the body not, the next search for `\r\n\r\n` could start inside the body
- **Fix:** keep `scan` at the head's length
- **Verification:** a `/crlf` route whose body contains `\r\n\r\n`, 5 000 requests, 0 errors (both readiness paths)

**2. Runner exit check inside `finally`**
- **Found during:** Task 2 (signal test)
- **Issue:** after Ctrl-C a server killed by the terminal's SIGINT would turn the exit into "server ended with -2"
- **Fix:** `stop()` never fails; `check_exit()` runs only on the normal path; SIGTERM ends with `FAIL: terminated`
- **Verification:** SIGINT and SIGTERM mid-run (via `timeout --preserve-status`): exit 1, no processes, no temp folder

**3. AC-5: benchmarking.md did not mention the js kind**
- **Found during:** UNIFY
- **Fix:** a "programs (`tools/hpcbench`)" section in benchmarking.md
- **Commit:** `5756994`

### Deferred Items

- `http_app` sends no `Date` header (SPEC §5.11.14). RFC 9110 §6.6.1 asks an origin server with a clock to send one, and Node does. This is a decision to make; a cached per-second string would cost little.
- CLAUDE.md and docs/internals/runtime.md say `cs_value` is 16 bytes, but `sizeof(cs_value)` is 32 (the inline range payload {start, stop, step} widens the union). Fix the docs. A 16-byte value would also halve the memory of list items and shrink map entries, which matters for the speed plans.
- `saxpy pen-fused` peaks at 584 MB RSS against C's 130 MB, and its ratio is 0.37× of c-fused on this EPYC (0.71× on the i7). It allocates a fresh 64 MB result per pass and collects late. This is a speed-plan candidate, not a Node.js gap.
- httpload.exe cross-builds but has not run on Windows. A Windows benchmark run was out of scope.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| `text * int` is not supported in cstar | The scratch server built its large body by joining a list |
| Linux caps one argv string at 128 KiB | `--expect-file` added |
| A background job in a script ignores SIGINT, so the first Ctrl-C test proved nothing | Retested with `timeout -s INT` / `-s TERM` |
| A second node (v24.23.0) in /usr/bin hid the no-node test | Tested with `PATH=/nonexistent` |
| Ledger times for 18-02 unify/transition and the 19-01 plan were estimates, one later than the commits that followed it | Corrected to the commit times (00db6a1) |
| Loopback runs on this 2-vCPU VM vary by up to 20% per run | Ratios come from medians over 5 rounds; vs-node.md says so |

## Next Phase Readiness

**Ready:**
- One command per comparison (`bash bench/run-server.sh 5`, `python3 tools/hpcbench/run.py`) to measure every speed change against the recorded baseline
- Ranked targets with profiles. wordfreq: libc malloc/free 32%, full GC 17%, text-set insert 10%, GC block allocation 8%, dynamic method calls 8%; `split` copies every piece and `lower()` always allocates. ptrlist: 256-byte instances (16× C's node), three cache lines per step; outside the kernel, building the instances takes 0.48 s.

**Concerns:**
- The speed target "match or beat Node.js" is still the assumed default (the question was skipped twice). The server already beats Node; wordfreq needs about 5×.
- Allocation and GC work touches the runtime's core (GC registry, text set, value size). It needs the full suite, GC-stress builds and A/B byte identity, as the performance rules require.

**Blockers:**
- None

---
*Phase: 19-speed-and-pm, Plan: 01*
*Completed: 2026-12-22*
