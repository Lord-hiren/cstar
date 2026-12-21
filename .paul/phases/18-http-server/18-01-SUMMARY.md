---
phase: 18-http-server
plan: 01
subsystem: runtime
tags: [http, http-1.1, event-loop, router, flask-style, keep-alive, pipelining]

requires:
  - phase: 17-event-loop
    provides: loop entries (cs_loop_ent), write queue, epoll/WSAPoll waits, run_loop/stop_loop
  - phase: 16-tcp-sockets
    provides: CS_SOCKET/CS_LISTENER, cs_os_net_*, tcp_listen's checks and texts
  - phase: 15-json
    provides: json_text (map/list replies), json_parse (req.json())
provides:
  - "http_app() builtin (92nd, shadowable): app.route/listen/close, host/port/closed"
  - "request value: method, path, params, query, headers, body, remote_host/port, text(), json()"
  - "HTTP/1.1 server in the C runtime on 17's loop: keep-alive, pipelining, HEAD, 100-continue, automatic 404/405/400/413/431/500/501/505"
  - "http_python harness check (27th CLI check)"
  - "fix: a nested function read as a value is the nested one (SPEC §7.2)"
affects: [18-02 static files + Windows parity, 19, docs, editor]

tech-stack:
  added: []
  patterns:
    - "native loop entries: e->app / e->hc make a connection driven from C, not by cstar callbacks"
    - "lingering close: shut the write side after the last reply, read to the client's end, then close"
    - "static reusable C scratch (reply, header offsets, joined values) so a raise mid-build leaks nothing"

key-files:
  created:
    - tests/cases/lib/httpc.cst
    - tests/cases/lib/httpuse.cst
    - tests/httpserver/server.cst
    - tests/httpserver/client.py
    - tests/cases/bi_http_app_{routes,returns,conn,errors}.*
    - tests/cases/rt_http_app_handler.*, err_http_app_arity.*, gc_http_app.*, imp_http_app_builtin.*
    - tests/cases/fn_nested_value_shadow.*
  modified:
    - SPEC.md (§5.11.14, §3.5, §5.11 list, arity/named-arg rows, feature list)
    - runtime/cstar_rt.h, runtime/cstar_rt.c
    - src/builtins.h, src/semantic.cpp, src/codegen.cpp
    - editors/vscode/src/extension.js, syntaxes/cstar.tmLanguage.json, test/smoke.js
    - tests/run_tests.sh, CLAUDE.md, README.md, CHANGELOG.md, docs/guide/*, docs/development/*

key-decisions:
  - "Final status codes are 200..599 (the plan said 100..599; a 1xx is never a final reply)"
  - "Content-Type from the handler replaces the default; Content-Length, Connection, Transfer-Encoding belong to the server"
  - "Route matching runs on the percent-decoded path (a %2F becomes a segment separator)"
  - "A refused or closing connection lingers (shutdown + drain) instead of closing with unread bytes"

patterns-established:
  - "In-process HTTP cases: tcp_connect + on_data client in tests/cases/lib/httpc.cst, stop_loop on EOF"
  - "Server-side harness checks write their port to a file (stdout to a pipe is buffered until exit)"

duration: ~45min
started: 2026-12-21T14:46:00+05:30
completed: 2026-12-21T15:35:00+05:30
description: "HTTP/1.1 server http_app() on the event loop: Flask-style routes and return values, keep-alive, pipelining, automatic error replies; 529/0 on Linux"
type: Summary
about: "cstar"
---

# Phase 18 Plan 01: HTTP server (`http_app`) Summary

**`http_app()` serves HTTP/1.1 from the C runtime on Phase 17's event loop: routes with `<name>`/`<path:name>` parameters, handlers that return text/bytes/JSON/None/`(body, status[, headers])`, keep-alive, pipelining, HEAD, 100-continue and automatic 404/405/400/413/431/500/501/505; verified on Linux by 9 new cases and Python's http.client (1 000 requests on 20 keep-alive connections).**

## Performance

| Metric | Value |
|--------|-------|
| Duration | ~45 min (plan commit 14:46 → last task commit 15:31) |
| Tasks | 3 of 3 completed |
| Commits | 6 (3c644de, eaace2a, 10f009e, eda260a, 92638d6, 421362a state) |
| Files modified | 46 (+3 098 / −58) |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: SPEC §5.11.14 settles the server's behaviour | Pass | Inserted before §5.12 (no renumbering); runnable example byte-exact under check_docs; exact error texts; deviations section. Differs from the plan in the status range (200..599) and header override rules, both written in SPEC first |
| AC-2: The server works on Linux | Pass | bi_http_app_routes/returns/conn/errors, rt_http_app_handler, err_http_app_arity, gc_http_app (10 000 keep-alive requests + 2 000 connections, handles and memory bounded), imp_http_app_builtin; http_python prints "http ok", server "cstar http server 1007", one expected stderr line; 3/3 repeat runs |
| AC-3: Nothing else changes and Windows still builds | Pass (local) | CI=true make test 529/0 (502 cases + 27 CLI checks), every old .out unchanged; make + make windows sdk 0 warnings; runtime -Wall -Wextra 0 with clang and llvm-mingw; smoke 1770/0; docs links 376/0, samples 71/0; 92 builtins wherever quoted. The Windows run itself waits on a push (http_python on Windows is 18-02) |

## Accomplishments

- One new heap pair (CS_APP, CS_REQUEST) and a native connection kind on 17's loop entries — no second loop, no threads, nothing blocking; a handler's exception becomes a 500 with the standard uncaught-error line, and the server keeps running.
- Byte-exact replies (fixed header order, Python 3.12 reason phrases, no Date/Server) so cases and the Python check compare whole responses.
- Robustness checked beyond the cases: a GC-at-every-safe-point build gave identical output; a planted route-order bug failed bi_http_app_routes.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Task 1: SPEC, compiler, editor, counts | `3c644de` | feat | SPEC §5.11.14; http_app shadowable, 0 args; editor docs/grammar/smoke; 91 → 92 |
| Task 2: runtime | `eaace2a` | feat | CS_APP/CS_REQUEST, parser, router, replies, listen via shared cs_net_listen |
| (found in Task 3) | `10f009e` | fix | nested function read as a value took a same-named top-level function |
| Task 2 refinements | `eda260a` | feat | lingering close; tuple-body error text (SPEC first) |
| Task 3: cases, http_python, docs | `92638d6` | test | 9 cases + fixtures, harness check, guide sections, counts |

Plan metadata: `f78a2d7` (plan), `421362a` (state after APPLY).

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `SPEC.md` | Modified | §5.11.14 and every builtin list/count/table row |
| `runtime/cstar_rt.{h,c}` | Modified | tags, payloads, switch sites, ~1 300 lines of server |
| `src/builtins.h`, `src/semantic.cpp`, `src/codegen.cpp` | Modified | http_app wiring; the nested-function-value fix |
| `editors/vscode/*` | Modified | BUILTIN_DOCS, METHOD_DOCS (route, listen, json, text, close), grammar, smoke section |
| `tests/cases/*http_app*`, `lib/httpc.cst`, `lib/httpuse.cst` | Created | the cases and in-process client |
| `tests/cases/fn_nested_value_shadow.*` | Created | regression case for 10f009e |
| `tests/httpserver/server.cst`, `client.py`, `tests/run_tests.sh` | Created/Modified | http_python check |
| `docs/guide/builtins.md`, `quick-reference.md`, `language-tour.md`, `README.md`, `docs/README.md`, `docs/development/*`, `CLAUDE.md`, `CHANGELOG.md` | Modified | guide section with runnable example, counts 92 / 27 / 529, changelog |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| Status 200..599 | a 1xx is an interim reply, never a handler's answer | SPEC §5.11.14; plan text superseded |
| Handler Content-Type replaces the default; Content-Length/Connection/Transfer-Encoding dropped from handler headers | the server owns framing; a wrong length would corrupt keep-alive | SPEC table |
| Lingering close (shutdown(SHUT_WR) then read to EOF) | closing with unread bytes sends RST and can destroy the error reply | no flaky 400/413/431/501 replies |
| Request maps built eagerly | simpler, cheap enough (gc_http_app: 12 000 requests ≈ 1 s) | no lazy state in CS_REQUEST |
| Connections found via the loop registry, not an app list | app.close() is rare; no second index to keep in sync | O(entries) close |
| 64 KiB head / 1 000 header lines / 16 MiB body / stop reading past 1 MiB queued replies | bounded memory per connection | SPEC limits + backpressure |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 1 | pre-existing compiler bug, essential, regression-tested |
| Scope additions | 2 | lingering close; tuple-body error text |
| Deferred | 1 | Windows run (push) |

**Total impact:** essential fixes; the API is as planned.

### Auto-fixed Issues

**1. Codegen: nested function read as a value**
- **Found during:** Task 3 (bi_http_app_conn failed with "global variable 'seen' used before assignment")
- **Issue:** `f = inner` inside a function declaring `inner():` emitted the top-level `inner` (also an entry function from inside a module); calls were right
- **Fix:** codegen's `VarRes::Function` checks the function's own nested declaration first (SPEC §7.2 rule 2)
- **Files:** src/codegen.cpp, tests/cases/fn_nested_value_shadow.*, CHANGELOG.md
- **Verification:** the case fails on the old compiler, passes now; 529/0
- **Commit:** 10f009e

### Scope additions

- Lingering close and the `body must be text, bytes, buffer, map, list or None, got <t>` error (both in SPEC first; eda260a).
- Plan Task 2 wording "maps built lazily where cheap" and "the app holds its open connections" were not followed (see Decisions).

### Deferred Items

- Windows run of everything in 18-01 (the cases go through cstar.exe in windows-test on the next push); http_python in the Windows harness → 18-02.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| Test server's printed port never reached the client (stdout to a pipe is buffered until exit, as in Python) | the server writes its port to a file, as tests/loop/server.cst does |
| `%2F` in a path splits a segment (decoded before matching) | kept (SPEC: matching on the decoded path); test changed |
| Fixture in tests/cases/lib must import siblings without `lib.` | `import httpc as h` |

## Next Phase Readiness

**Ready:**
- 18-02 can add static files on the same router and reply builder, and the Windows side: http_python (or an http_winsock check) in tests/run_tests_windows.sh, windows-test proof.

**Concerns:**
- None of 18-01 has run on Windows; the lingering close uses `shutdown(SD_SEND)` there.
- No timeouts: an idle or draining client holds its connection until it closes (documented).
- stdout is not flushed before run_loop() waits; a server's "listening on…" line through a pipe appears only at exit (Python behaves the same).

**Blockers:**
- None (the push is yours when convenient).

---
*Phase: 18-http-server, Plan: 01*
*Completed: 2026-12-21*
