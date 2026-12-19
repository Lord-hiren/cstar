---
phase: 14-memory
plan: 02
subsystem: runtime
tags: [process-memory, proc_open, native-interop, process_vm_readv, ReadProcessMemory, gc, spec-15.6]

requires:
  - phase: 14-memory
    provides: 14-01 buffer (CS_BUFFER storage for write(…, buffer); the shadowable-builtin recipe; method dispatch)
  - phase: 13-ffi-extern
    provides: the ptr type (b.ptr().address in the own-process cases), the Windows harness pattern
  - phase: 11-interop-design
    provides: tests/spikes/interop/procmem.c (the OS calls and their error classification)
provides:
  - the CS_PROCESS heap kind (pid, open flag, Windows HANDLE), closed by close() and by the sweep
  - shadowable builtin proc_open(pid) (83 builtins) and process methods read/write/close, attributes pid/closed
  - cs_os_proc_* (POSIX: /proc/<pid>/mem access check + process_vm_readv/writev; Windows: OpenProcess + Read/WriteProcessMemory)
  - all-or-nothing writes (read the range first, write the original back if the write fails part-way)
  - harness checks against a second process on Linux and Windows (procmem_other, procmem_denied, procmem_gone)
  - SPEC §15 fully implemented (status note updated)
affects: [v0.5 release notes, the first Windows CI run of Phases 11–14, v0.6 planning]

tech-stack:
  added: []
  patterns:
    - "An OS handle owned by a heap object: close() and the sweep share one release path and clear the open flag"
    - "A failed OS read allocates nothing in the collector: malloc scratch first, GC bytes after success"
    - "Cases that use the own process print comparisons, never raw pids or addresses (one .out for both OSes)"

key-files:
  created:
    - tests/cases/proc_self.*, proc_errors.*, rt_proc_closed.*, err_proc_arity.*, gc_proc_handles.*, bi_proc_shadow.*, bi_buffer_identity.*
    - tests/cases/lib/proctest.h, tests/cases/lib/proclib.cst
    - tests/procmem/target.c, tests/procmem/peek.cst
  modified:
    - runtime/cstar_rt.{h,c}, runtime/cstar_rt_win.c, src/{builtins.h,semantic.cpp,codegen.cpp}
    - SPEC.md §3.5, §5.11.1, §15 status note, §15.6, §15.8
    - tests/run_tests.sh, tests/run_tests_windows.sh, CLAUDE.md, docs/development/building-and-testing.md
    - editors/vscode/*, docs/guide/*, docs/README.md, README.md, docs/internals/runtime.md, CHANGELOG.md

key-decisions:
  - "proc_open's pid is an int, not a bool; ≤ 0 or above 2³¹−1 is `no process with id <pid>`"
  - "Check order in read/write: closed, argument types, values, then the OS; n == 0 / empty data never reach the OS"
  - "A process that exits after proc_open: Linux `no process with id`, Windows `cannot read/write` (documented OS difference)"
  - "Linux holds no handle (the /proc/<pid>/mem open is only the access check); Windows owns a HANDLE"
  - "process_vm_readv/writev are declared in the runtime; the file keeps _POSIX_C_SOURCE"

patterns-established:
  - "OS-differing cases print the same line on both OSes (`ro: ok`) so one .out serves both"

duration: ~40 min (plan 11:08, apply 11:27–11:43, unify 11:45, IST)
started: 2026-12-19
completed: 2026-12-19
description: "Other-process memory: proc_open(pid) → a process with all-or-nothing read/write/close on Linux (process_vm_readv/writev) and Windows (Read/WriteProcessMemory), exact §15.8 errors, collector-closed handles, and second-process harness checks — SPEC §15 complete, 83 builtins"
type: Summary
about: "cstar"
---

# Phase 14 Plan 02: Other-process memory Summary

**`proc_open(pid)` opens a process (another one or the program's own) and reads and writes its memory all-or-nothing on
Linux and Windows, with the exact SPEC §15.8 errors and handles the collector closes. With it, all of SPEC §15 is
implemented, and cstar has 83 builtins.**

## Performance

| Metric | Value |
|--------|-------|
| Duration | ~40 min on 2026-12-19 (plan 11:08, Task 1 11:27, Tasks 2–3 by 11:40, extras 11:43, IST) |
| Tasks | 3 of 3 completed (+1 follow-up docs commit) |
| Files modified | 44 (6 runtime/compiler, SPEC, 24 test files and harnesses, 13 docs/editor) — +1168/−70 |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: Reading and writing a process the program may debug | Pass | proc_self (own process: bytes and buffer writes, read 0, empty writes, pid/closed/type/display); procmem_other (a separate target with PR_SET_PTRACER_ANY: reads `88 77 …`, writes 42, the target reports 42) |
| AC-2: Every error is the §15.8 text, all-or-nothing | Pass | proc_errors: address 0, a range running onto a PROT_NONE page (read returns nothing, write leaves `ABCD` unchanged), 1<<47, a read-only page (Linux: `cannot write`, Windows either outcome prints `ok`), negative values, wrong types, closed process, ids 0/-1/INT64_MIN/2³¹/2³¹−1, unhashable; rt_proc_closed (uncaught, file:line); procmem_gone (`no process with id PID`) |
| AC-3: Permission refused where the OS refuses | Pass (Linux) | procmem_denied runs peek as nobody via setpriv (this machine is root) → `permission denied for process PID`. Windows: pid 4 (System) in run_tests_windows.sh — runs on the first push |
| AC-4: Handles never leak | Pass | gc_proc_handles: 20 000 unclosed opens with allocation pressure, open-handle count growth < 64 → `bounded` (Linux /proc/self/fd; Windows GetProcessHandleCount on push) |
| AC-5: Nothing regresses; the section is complete | Pass | make/make windows/make sdk warning-free; make test 486/0; smoke 1625/1625; check_docs 64 samples + 372 links; A/B of 456 pre-existing cases vs the 14-01 driver: 0 diffs (stdout, stderr, exit); 83 builtins everywhere stated; SPEC §15 status note: all of §15 runs on Linux and Windows |

## Accomplishments

- A `process` value with OS code behind `cs_os_proc_*` on both OSes; the runtime cross-compiles for Windows and
  compiles for Linux with no warnings under `-Wall -Wextra`.
- Writes are all-or-nothing even though both OSes stop part-way: the range is read first and restored if the
  write fails (verified with a two-page mapping whose second page is inaccessible).
- The harness reads and writes a real second process on Linux (and, written, on Windows), including the refused
  and exited cases; a check that cannot be produced is SKIP and fails under CI=true.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Task 1: SPEC, process kind, proc_open, own-process cases | `340ea3c` | feat | CS_PROCESS, cs_os_proc_* (POSIX + Windows), proc_open + read/write/close, 7 cases + 2 fixtures |
| Task 2: another process — target and harness checks | `a509449` | test | tests/procmem/target.c + peek.cst, procmem_other/denied/gone in both harnesses, docs of the checks |
| Task 3: editor words, docs and gates | `28b8572` | docs | editor (builtin, methods, smoke section), guides, 82 → 83, CHANGELOG, SPEC status note |
| Follow-up: method tables and counts | `09e87c4` | docs | buffer/process rows in quick-reference §17, a native-memory row in the tour, getattr/read docs, stale "eighty" comment, CHANGELOG 82 |

Plan metadata: `25fb2fe` (plan), `8d79443` (state after apply).

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `runtime/cstar_rt.{h,c}` | Modified | CS_PROCESS kind and every site CS_FILE has; POSIX cs_os_proc_*; proc_open and process methods; buffer `is`/`id()` fix |
| `runtime/cstar_rt_win.c` | Modified | OpenProcess / Read/WriteProcessMemory / CloseHandle |
| `src/builtins.h`, `src/semantic.cpp`, `src/codegen.cpp` | Modified | proc_open shadowable, arity 1, lowered to cs_builtin_proc_open |
| `SPEC.md` | Modified | §3.5/§5.11.1 counts, §15.6 decisions as sentences, §15.8 TypeError row, §15 status note |
| `tests/cases/proc_*`, `rt_proc_closed.*`, `err_proc_arity.*`, `gc_proc_handles.*`, `bi_proc_shadow.*`, `bi_buffer_identity.*` | Created | AC-1, AC-2, AC-4 and the shadowing rule; buffer identity regression |
| `tests/cases/lib/proctest.h`, `lib/proclib.cst` | Created | two-page mapping and handle count helpers; import fixture |
| `tests/procmem/target.c`, `peek.cst` | Created | the second process and the reader |
| `tests/run_tests.sh`, `tests/run_tests_windows.sh` | Modified | procmem checks (23 CLI checks on Linux), SKIP reporting |
| `editors/vscode/*` | Modified | proc_open, read/write/close docs, grammar, smoke section |
| `docs/guide/*`, `docs/README.md`, `README.md`, `docs/internals/runtime.md`, `CHANGELOG.md`, `CLAUDE.md`, `docs/development/building-and-testing.md` | Modified | Other processes section, counts, method tables, process-handle notes, harness description |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| All-or-nothing writes by reading the range first and restoring on failure | Both process_vm_writev and WriteProcessMemory keep a partial write; SPEC §15.6 says nothing changes | One extra read per write; a write-only mapping can't be written (none exist in practice) |
| Read into malloc scratch, allocate the GC `bytes` only after success | A failed read must return and allocate nothing | No collector allocation on the error path |
| The plan's <decisions> block as written (pid type, check order, exited-process texts per OS, no Linux handle, declared process_vm_*) | Settled in planning | SPEC §15.6/§15.8 sentences and rows |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 1 | Essential: a 14-01 buffer bug, with its regression case |
| Scope additions | 2 | Small docs: quick-reference §20 rewritten (a deferred item), method-table rows |
| Process | 1 | Two sessions applied the plan concurrently; resolved without lost or duplicated commits |

**Total impact:** essential fixes and small docs completions; no scope creep in the language or runtime.

### Auto-fixed Issues

**1. Correctness — `is` and `id()` made every buffer the same object**
- **Found during:** Task 1 (cs_identical/cs_builtin_id gained CS_PROCESS next to CS_FILE)
- **Issue:** CS_BUFFER was missing from `cs_identical` and `cs_builtin_id`, so two distinct buffers were `is`-identical
  with equal `id()` (14-01 regression)
- **Fix:** CS_BUFFER added to both switch lists (identity by object pointer)
- **Files:** runtime/cstar_rt.c; case `bi_buffer_identity`; CHANGELOG notes it in the buffer entry (unreleased)
- **Verification:** bi_buffer_identity; buffer cases' outputs unchanged; A/B 0 diffs
- **Commit:** `340ea3c`

### Scope additions

- quick-reference.md §20 "Not available yet" brought up to date (`28b8572`), resolving the deferred item from 12-01.
- `09e87c4`: buffer and process rows in quick-reference §17, a native-memory row in the tour's builtin table, the
  getattr/`process.read` editor docs, a stale "all eighty" comment, and the CHANGELOG "82 builtins" contradiction.

### Process deviation

Two Claude sessions applied 14-02 at the same time in one checkout. Task 1 was committed once (`340ea3c`, after an
independent re-verification by the second session: build, make windows, -Wall -Wextra on both OS runtimes, make test,
A/B 456/0). Task 3 was done twice — once in an isolated worktree — and only the differences were kept, as `09e87c4`;
the worktree and its branch were removed.

### Deferred Items

None new. Known issue 12 (`cs_ng_ok_<g>` unused under -Wall) appears in the gen.c of proc_errors and
gc_proc_handles, as recorded.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| Concurrent sessions in one working tree | The later session stopped, worked only in a worktree, and merged differences after the first session's commits |
| procmem_denied can't be produced as non-root with ptrace_scope 0 | SKIP with the reason; CI (non-root, scope 1; root containers) always runs it |

## Next Phase Readiness

**Ready:**
- SPEC §15 is complete: Phase 14 and milestone v0.5 Native Interop are code-complete.
- Local `main` was fast-forwarded to `09e87c4` (your request), carrying Phases 11–14.

**Concerns:**
- Nothing from Phases 11–14 has run on real Windows: the first push runs the Windows suite, including
  procmem_other_win, procmem_denied_win (pid 4) and procmem_gone_win, gc_proc_handles via GetProcessHandleCount and
  the read-only-page line of proc_errors. A fix round is likely.
- v0.4.0 is still unpublished; the v0.4 and v0.5 milestone closes wait on publishing.

**Blockers:**
- None in code. Pushing needs GitHub credentials (you).

---
*Phase: 14-memory, Plan: 02*
*Completed: 2026-12-19*
