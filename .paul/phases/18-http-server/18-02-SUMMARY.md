---
phase: 18-http-server
plan: 02
subsystem: runtime
tags: [http, static-files, content-type, last-modified, conditional-get, path-containment, windows, winsock]

requires:
  - phase: 18-http-server (18-01)
    provides: http_app router, reply builder (cs_hc_ob/cs_hc_send), automatic replies, lingering close, http_python check
  - phase: 17-event-loop
    provides: loop entries and write queue the replies go through
provides:
  - "app.static(prefix, folder): GET/HEAD file serving under a URL prefix (a method; builtins stay 92)"
  - "fixed extension → Content-Type table; index.html; 301 to the slashed folder URL; Last-Modified + If-Modified-Since → 304"
  - "no escape from the folder: '.', '..', dot files, '\\', ':', NUL → 404; real-path containment after the open; 403 when the OS refuses"
  - "cs_os_realpath / cs_os_file_info on POSIX and Windows (GetFinalPathNameByHandleW, case-insensitive compare)"
  - "http_python extended (Last-Modified, 304, symlink escape, 403, 1 MiB file); http_winsock e2e in the Windows harness"
affects: [19 benchmarks, docs, editor, Windows CI]

tech-stack:
  added: []
  patterns:
    - "mounts are malloc'd C strings on cs_happ (nothing for the GC to mark), freed with the app"
    - "dates formatted and parsed by hand (IMF-fixdate only): no strptime, no locale"
    - "containment checked on the opened file's real path, not on the requested text"

key-files:
  created:
    - tests/cases/bi_http_app_static.{cst,out}
    - tests/cases/bi_http_app_static_errors.{cst,out}
    - tests/cases/lib/www/** , tests/cases/lib/www2/**
  modified:
    - SPEC.md (§5.11.14 "Static files", errors, deviations)
    - runtime/cstar_rt.c, runtime/cstar_rt_win.c
    - tests/httpserver/server.cst, tests/httpserver/client.py
    - tests/run_tests.sh, tests/run_tests_windows.sh
    - editors/vscode/src/extension.js, editors/vscode/test/smoke.js
    - docs/guide/builtins.md, docs/guide/quick-reference.md, docs/development/building-and-testing.md
    - CHANGELOG.md, .gitattributes

key-decisions:
  - "A file that cannot be read to its end is a 500 with `static file '<path>' could not be read` (SPEC addition during APPLY)"
  - "A NUL in static()'s folder argument ends <f> in the error text (SPEC addition during APPLY)"
  - "Static fixtures are -text in .gitattributes: served byte for byte"
  - "Windows proof deferred: the push checkpoint answered 'next' (later)"

patterns-established:
  - "Static-file behaviour is verified both in-process (lib/httpc.cst case, dates masked) and out-of-process (client.py with a fixed os.utime mtime)"

duration: ~1 session (2026-12-21)
started: 2026-12-21T10:25:00Z
completed: 2026-12-22
description: "app.static(prefix, folder) serves a folder over http_app with Content-Type, index.html, 301, Last-Modified/304 and real-path containment on Linux and Windows; Windows run waits for a push"
type: Summary
about: "cstar"
---

# Phase 18 Plan 02: Static files + Windows parity Summary

**`app.static(prefix, folder)` turns an http_app into a static site: GET/HEAD with a fixed Content-Type table, index.html, a 301 for a folder asked without its `/`, Last-Modified and If-Modified-Since → 304, and no path out of the folder. It is implemented for both OSes and passes every Linux check. The Windows run (http_winsock + the http_app cases in windows-test) waits for a push.**

## Performance

| Metric | Value |
|--------|-------|
| Started | 2026-12-21 (plan 10:25Z) |
| Applied | 2026-12-21 (Tasks 1–3, 16:54 +0530) |
| Unified | 2026-12-22 |
| Tasks | 3 of 3 auto completed; checkpoint answered "next" |
| Files modified | ~35 (incl. 13 fixture files) |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: SPEC settles static files first | Pass | §5.11.14 "Static files" written in 26697cf before the runtime; two text additions during APPLY (could-not-be-read 500, NUL in folder), each in SPEC with its code; "later plan" sentence gone; SPEC/guide samples run under check_docs (376/0 + 72/0) |
| AC-2: Static files work on Linux | Pass | bi_http_app_static (323-line .out, Last-Modified masked) and bi_http_app_static_errors; http_python 3/3 runs with exact Last-Modified, 304/200, symlink escape → 404, chmod 000 → 403 (verified with root's DAC-bypass capabilities dropped), 1 MiB byte-identical; planted bugs (dot-segment check, containment) failed the case / http_python |
| AC-3: The HTTP server runs on Windows | Partial (deferred) | Windows code (realpath via GetFinalPathNameByHandleW, file info, case-insensitive containment) compiles with 0 warnings in `make windows sdk` and llvm-mingw -Wall -Wextra; http_winsock is in run_tests_windows.sh (`bash -n` clean). Not run on Windows: push checkpoint answered "next" |
| AC-4: Nothing else changes | Pass | CI=true make test 531/0 (504 cases + 27 checks), no existing .out changed, builtins 92, METHOD_DOCS has `static`, smoke 1775/0 |

## Accomplishments

- Static file serving with browser caching on the 18-01 server, without a handler per file.
- Path containment on two levels: refused segments in the decoded path, then the opened file's real path must sit under the folder's real path (symlinks out of the folder → 404).
- A Windows e2e check (http_winsock) ready for the next windows-test run, alongside loop_winsock.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Plan | `cca1cac` | docs | 18-02 plan |
| Task 1: SPEC, editor, guides | `26697cf` | feat | SPEC §5.11.14 static files; METHOD_DOCS, smoke; builtins.md, quick-reference, CHANGELOG |
| Task 2: runtime | `b651aec` | feat | mounts, real-path containment, Content-Type table, Last-Modified/304, 301; cs_os_realpath/file_info both OSes |
| Task 3: tests | `18528f6` | test | two cases + fixtures, http_python static script, http_winsock; 531 checks |
| State | `881e699` | docs | push checkpoint |

## Deviations from Plan

| Type | Count | Impact |
|------|-------|--------|
| SPEC additions during APPLY | 2 | Small, written into SPEC with the code |
| Fixture addition | 1 | `lib/www2` for the longest-prefix and shadowing cases |
| Deferred | 1 | Windows run (AC-3) |

1. **Unreadable file text.** The plan named only the too-large 500. A file that opens but cannot be read to its end now also gives a 500, with `static file '<path>' could not be read` (b651aec, SPEC first in the same commit).
2. **NUL in folder.** A NUL in `static()`'s folder argument ends `<f>` in the error text, as for tcp hosts (18528f6).
3. **Second fixture folder** `tests/cases/lib/www2` (a second mount); both folders are `-text` in .gitattributes.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| Running as root bypasses chmod 000, so the 403 check would skip | Verified once with DAC-bypass capabilities dropped; the check itself skips as root (noted) |

## Next Phase Readiness

**Ready:**
- Phase 18 complete on Linux: http_app + static files specified, implemented, tested.
- Phase 19 (benchmarks) can measure the server as built.

**Concerns:**
- Phases 16–18 have not yet run on Windows for this code: phase-17-event-loop and phase-18-http-server are not on GitHub, phase-16-tcp-sockets is at c24687c (without d6afe32). One push of phase-18-http-server covers all three; expect a possible fix round (WSAPoll loop, shutdown(SD_SEND), GetFinalPathNameByHandleW paths).

**Blockers:**
- None for planning Phase 19.

---
*Phase: 18-http-server, Plan: 02*
*Completed: 2026-12-22*
