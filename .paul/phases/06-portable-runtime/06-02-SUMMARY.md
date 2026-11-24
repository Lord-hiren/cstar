---
phase: 06-portable-runtime
plan: 02
subsystem: runtime-http
tags: [windows-port, http, winhttp, libcurl, echo-server, test-harness, security-fix, stdin-leak]

# Dependency graph
requires:
  - phase: 06-portable-runtime
    provides: "06-01: cstar_rt_win.c and the cs_http_perform seam, make test-windows"
provides:
  - "http_get/http_post on Windows over WinHTTP, same request/response bytes as libcurl on Linux"
  - "tests/http/ (echo server, client, expected.out) and the http_local check on both OSes (suite 384 = 369 + 15)"
  - "Linux fix: a None POST body no longer sends the program's stdin"
affects: [Phase 7 bundled compiler (programs link winhttp, a system DLL), Phase 9 CI (http_local needs python3), Phase 10 installer (no HTTP/TLS libraries to ship)]

# Tech tracking
tech-stack:
  added: ["WinHTTP (winhttp.dll, part of Windows; -lwinhttp from llvm-mingw)"]
  patterns:
    - "One behavioural test, two OSes: a local server whose output depends only on what the client controls, compared against one expected file"
    - "A test that pipes data into stdin catches any library that silently reads it"

key-files:
  created:
    - tests/http/echo_server.py
    - tests/http/client.cst.in
    - tests/http/expected.out
  modified:
    - runtime/cstar_rt_win.c
    - runtime/cstar_rt.c
    - src/platform_win.cpp
    - tests/run_tests.sh
    - tests/run_tests_windows.sh
    - SPEC.md

key-decisions:
  - "HTTP on Windows = WinHTTP (checkpoint): nothing shipped; Windows certificates and proxy; error texts differ by OS"
  - "Fix the Linux None-body stdin leak (your approval, an exception to the plan's boundary)"
  - "Link -lwinhttp directly: +0.5 ms start-up, under the 2 ms bound"

patterns-established:
  - "Rebuild-and-compare any OS-specific I/O path against one shared expected file"

# Metrics
duration: ~1 h of work across two sessions (plan 17:14Z 18 Nov → last commit 17:37Z 24 Nov; the gap was a pause and two log reviews)
started: 2026-11-18T17:14:11Z
completed: 2026-11-24T17:37:42Z
description: "HTTP builtins on Windows over WinHTTP, byte-identical to libcurl on Linux (http_local on both OSes); a Linux http_post None-body stdin leak fixed; Phase 6 complete"
type: Summary
about: "cstar"
---

# Phase 6 Plan 02: HTTP on Windows — Summary

**`http_get` and `http_post` work on Windows.** They use WinHTTP, which is part of Windows, so the SDK installs nothing
for HTTP. One local echo-server test proves the requests and responses are byte-identical to libcurl on Linux. The
test also found a real Linux bug, now fixed: `http_post(url, None)` sent the program's stdin to the server. This plan
completes Phase 6: the whole runtime runs on Windows.

| Check | Result |
|---|---|
| `http_local` on Linux (libcurl) | **pass**, output == `tests/http/expected.out` |
| The same check on Windows (WinHTTP, through `cstar.exe`) | **pass**, the same file |
| Negative run (a wrong `expected.out`) | fails as it should; no stray server process after any run |
| Linux | make test **384/0**; A/B **368/368** vs `869de6e` |
| Windows | make test-windows **369/369** + **6/6** end-to-end (incl. `http_local_winhttp`) |
| Gates | make / make windows warning-free; runtime `-Wall -Wextra` clean on both compilers; smoke **1363/0**; check_docs 323 / 0 broken + 53 samples; fresh clone green |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: The library is chosen | ✅ Pass | WinHTTP, chosen at the checkpoint. Recorded in STATE and in PROJECT Key Decisions; SPEC §10 names it |
| AC-2: The same requests and responses on both OSes | ✅ Pass | `expected.out` matches on both: GET, POST (default and caller Content-Type), None body, CRLF and blank caller header lines, 404, an unfollowed 302, UTF-8, 300 KB, and `0` for a closed port |
| AC-3: Windows behaviour matches the contract | ✅ Pass | Redirect policy NEVER, no decompression, one session (pooled connections), 30 s per step, Windows certificate store and proxy, `0\n<WinHTTP text>` on failure. Only http/https are accepted: `ftp://` gives "The URL does not use a recognized protocol". Programs without HTTP are unaffected (+0.5 ms start-up) |
| AC-4: Everything else unchanged; Phase 6 complete | ✅ Pass | 384/0, A/B 368/368, Windows 369/369 + HTTP, smoke 1363/0 (editor text updated, same assertions), check_docs 0 broken, fresh clone. Every doc says 384 (369 + 15) |

## Accomplishments

- **HTTP works on Windows without shipping a library.** The WinHTTP client in `cstar_rt_win.c` (454 lines in total
  now) follows the libcurl client's contract: header order, defaults, no redirects, no decompression, keep-alive.
- **One test proves it on both OSes.** `tests/http/echo_server.py` echoes only what the client controls, so the same
  `expected.out` holds for libcurl and for WinHTTP. Windows programs reach the WSL-hosted server at `127.0.0.1`.
- **A security bug is fixed on Linux.** libcurl filled a POST with no data from stdin, so a program's piped input
  could be sent to a remote server, and at a terminal the call would hang. The fix makes the body empty, as SPEC
  required all along.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Plan | `bc6b14a` | docs | Plan 06-02 |
| Checkpoint | — | decision | WinHTTP |
| Task 1: Windows HTTP client | `7e3c7f5` | feat | `cs_http_perform` over WinHTTP; `-lwinhttp`; SPEC §5.11.8/§10 |
| Task 2: one HTTP test for both OSes | `138c406` | test | `tests/http/`, check (o) `http_local`, the Windows check; the Linux None-body fix with SPEC |
| Task 3: docs, editor, counts | `62cb380` | docs | Editor text, counts 384, building-and-testing, cli.md, CHANGELOG |
| Task 3 fix | `07a8b2f` | fix | Editor hover text: an apostrophe broke the JS string (smoke crashed) |

Plan metadata: committed with this SUMMARY (phase transition commit).

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `runtime/cstar_rt_win.c` | Modified | WinHTTP client: session, URL cracking, http/https only, headers, send/receive, error text via `FormatMessageW` |
| `src/platform_win.cpp` | Modified | `program_link_args()` adds `-lwinhttp` |
| `runtime/cstar_rt.c` | Modified | libcurl: a None body is empty with no Content-Type; a text body is sent at its exact size |
| `tests/http/echo_server.py`, `client.cst.in`, `expected.out` | Created | The shared HTTP test |
| `tests/run_tests.sh` | Modified | Check (o) `http_local`; the EXIT trap also kills the server; fifteen checks |
| `tests/run_tests_windows.sh` | Modified | `http_local_winhttp` through `cstar.exe` |
| `SPEC.md` | Modified | §5.11.8: error text per library; None body and exact bytes; no redirects or decompression. §10: Windows HTTP rules |
| `editors/vscode/src/extension.js`, `snippets/cstar.json` | Modified | "libcurl on Linux, WinHTTP on Windows" |
| `README.md`, `CLAUDE.md`, `Installing guide.md`, `docs/guide/{getting-started,cli}.md`, `docs/development/building-and-testing.md`, `CHANGELOG.md` | Modified | Counts 384 = 369 + 15; `python3` for make test; Windows HTTP; Added/Fixed entries |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| WinHTTP for Windows (checkpoint) | Built into Windows: nothing to ship or patch, the system's certificates and proxy | Phase 10's installer carries no HTTP/TLS libraries; connection-error texts differ by OS (documented) |
| Fix the Linux None-body bug (your approval) | SPEC already said "None sends an empty body"; the bug leaked stdin and could hang at a terminal | A deliberate exception to the plan's "don't change the Linux client" boundary; guarded by `http_local` |
| Send text bodies at their exact size on Linux | The reused curl handle needs an explicit size after a None body; it also stops truncation at a NUL byte | Same bytes as WinHTTP |
| Link winhttp directly | Measured +0.49 ms per program start (3.43 → 3.92 ms) | No lazy-loading code needed |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Approved exception | 1 | Linux HTTP client fixed (security) |
| Auto-fixed | 2 | A Windows URL check; an editor syntax error |
| Scope additions | 1 | Counts corrected from 06-01 |
| Deferred | 0 | — |

**Total impact:** one Linux behaviour change, for a bug that contradicted SPEC, approved before it was made.
Everything else went as planned.

### Approved Exception

**Linux `http_post(url, None)` sent the program's stdin.**
- **Found during:** Task 2. The first client run piped `STDIN-DATA-MUST-NOT-BE-SENT`, and it appeared as the body.
  libcurl also added `Content-Type: application/x-www-form-urlencoded`.
- **Asked:** the plan's boundary said not to change the Linux client, so execution stopped for your decision. You
  chose "Fix Linux".
- **Fix:** `CURLOPT_POSTFIELDSIZE_LARGE` is always set (0 and `""` for None), and an empty `Content-Type:` entry
  removes curl's default when the caller gives none.
- **Commit:** `138c406`.

### Auto-fixed Issues

**1. [Windows] `ftp://` URLs passed URL cracking**
- **Issue:** WinHTTP would have sent an HTTP request to the FTP port.
- **Fix:** any scheme other than http/https gives status 0 and "The URL does not use a recognized protocol".
- **Commit:** `7e3c7f5`.

**2. [Editor] The new hover text broke `extension.js`**
- **Issue:** "library's" inside a single-quoted JS string made the smoke test crash.
- **Fix:** reworded; smoke 1363/0, also on a fresh clone of the final commit.
- **Commit:** `07a8b2f`.

### Scope Additions

- 06-01 had added `bi_input_crlf` without updating the suite counts (the docs said 382/368). All counts now say
  384 = 369 + 15.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| The fresh-clone script does not run the smoke test, and the editor fix came after the clone | Ran smoke on a fresh clone of `07a8b2f`: 1363/0 |
| Unrelated user requests (two trading-bot log reviews) paused the work | Resumed from STATE; no effect on the plan |

## Next Phase Readiness

**Ready:**
- **The whole runtime runs on Windows:** printing, files, input, clocks, exceptions and HTTP. Every test program and
  the HTTP check pass natively through `cstar.exe`.
- **Phase 7 (bundled compiler)** only has to replace the test-only forwarding `clang.exe` with a real Windows clang.
  Programs need nothing outside Windows: UCRT and winhttp are system DLLs.

**Concerns:**
- **Phase 7 must size the compiler bundle.** llvm-mingw's Windows-hosted build is 182 MB; TinyCC can't compile the
  SIMD kernels.
- **Windows allocation speed** is still about 3× slower than Linux (deferred, 06-01).
- **`make test` now needs `python3`.** CI's Ubuntu image has it; Phase 9's Windows CI must provide it too.

**Blockers:**
- None

---
*Built with PAUL Framework v1.4 · https://chrisai.cv/skool · https://youtube.com/@chris-ai-systems*
*Phase: 06-portable-runtime, Plan: 02*
*Completed: 2026-11-24*
