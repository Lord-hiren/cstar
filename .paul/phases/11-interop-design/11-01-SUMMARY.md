---
phase: 11-interop-design
plan: 01
subsystem: language-design
tags: [interop, ffi, spec, gc, dlopen, LoadLibraryExW, process_vm_readv, ReadProcessMemory, buffer]

requires:
  - phase: 10-installers-release
    provides: the 0.4.0 toolchain, runtime and llvm-mingw cross-build the prototypes link against
provides:
  - SPEC §4.5 (three contextual declaration shapes) and SPEC §15 Native interop, approved
  - docs/internals/runtime.md § "Native code and the GC"
  - docs/design/interop-notes.md (decisions, rejected options, prototype results, settled questions)
  - tests/spikes/interop/ (five prototypes + run.sh, not in make test)
  - the Phase 12–14 plan split in ROADMAP.md
affects: [Phase 12 C functions, Phase 13 extern/FFI, Phase 14 buffer + process memory, editor extension words]

tech-stack:
  added: []
  patterns:
    - "native call = check all args left to right → copy texts → call → copy result before the next safe point"
    - "one library slot per extern block, one typed pointer per declaration, resolved lazily"

key-files:
  created:
    - tests/spikes/interop/{proto.h,c_function.c,extern_call.c,buffer.c,procmem.c,gc_stress.c,*.expected,run.sh,README.md}
    - docs/design/interop-notes.md
  modified: [SPEC.md, docs/internals/runtime.md, docs/reference/spec-map.md, docs/README.md, .paul/ROADMAP.md]

key-decisions:
  - "SPEC §15 approved as drafted (2026-12-16): cfunc/cinclude/extern contextual; buffer little-endian + _be; lazy library load, OSError at the call, retried"
  - "Windows library search = program folder + System32 (no PATH, no current folder); relative paths resolve from the .cst file's folder at compile time"
  - "No ptr arithmetic or ptr-from-int; u64 results above 2^63-1 raise; callbacks/structs/varargs/threads out of 0.5"
  - "Builtins buffer/buffer_from/proc_open are shadowable (80 → 83 in 0.5)"

patterns-established:
  - "Design phases prove each mechanism with generated-C-shaped prototypes against the real runtime, including a mutation check that shows the test can fail"
  - "Spec-ahead-of-code sections carry a status note and no-run examples; the forms stay rejected until implemented"

duration: one session (not timed)
started: 2026-12-16
completed: 2026-12-16
description: "SPEC §15 native interop (C functions, typed extern, buffer, other-process memory, GC rules) approved, backed by five prototypes that run on Linux and cross-build for Windows"
type: Summary
about: "cstar"
---

# Phase 11 Plan 01: Interop design Summary

**SPEC §15 is written and approved. It covers C functions (`cfunc`), typed `extern` declarations
loaded with dlopen/LoadLibraryExW, `buffer`, and other-process memory, with exact conversions, a
table of quoted errors and GC rules. Each mechanism was first proven by a prototype that runs on
Linux and builds for Windows.**

## Performance

| Metric | Value |
|--------|-------|
| Duration | one session, 2026-12-16 (not timed) |
| Tasks | 3 of 3 (2 auto, 1 checkpoint) |
| Files | 15 created, 5 modified |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: each mechanism proven before it is specified | Pass | `run.sh`: 11 passed, 0 failed. On Linux, the 5 prototypes run and match their `.expected` files, and the gc_stress mutation fails as it must (2000/2000 lost). The 5 Windows builds have 0 warnings (llvm-mingw `-Werror`). The Windows runs are deferred, as the plan says. |
| AC-2: SPEC §15 specifies the whole surface | Pass | The grammar is in §4.5 (new rules only). §15.1–§15.9 cover the safety model, types and conversions, `cfunc`/`cinclude`, `extern` with library naming, search, load time and errors per OS, `buffer`, process memory per OS, GC rules (linked to runtime.md), compile and runtime error tables, and the scope cuts. The SPEC diff is additions only. check_docs: 362 links, 55 samples. |
| AC-3: nothing existing changes behaviour | Pass | No `src/`, `runtime/`, test case or editor file was touched. `make` had nothing to do; make test 403/403; smoke 1419/1419. |
| AC-4: you approved the design | Pass | Checkpoint answered "approved" (2026-12-16). |

## Accomplishments

- **A complete, normative interop surface.** Phases 12–14 can be planned from §15 without open design
  questions. Every conversion and error message is fixed, including NUL bytes in text, invalid
  UTF-8 results, integer ranges, `u64` above the `int` range, and the library, process and bounds
  errors.
- **Evidence for the key claims:**
  - a call through a typed pointer costs the same as a direct call (10.6–10.8 vs 9.9–10.5 ns);
  - the existing frame and temp-slot discipline keeps native-call arguments alive even through a
    collection forced inside the call;
  - opening `/proc/<pid>/mem` gives Linux the same refusal point as Windows' `OpenProcess`.
- **Findings Phase 12 must act on:**
  - a heap text copy leaks when a C body calls `cstar_raise`;
  - the runtime has no public entry to copy a C string into a GC text (`cs_text_from_c` is
    needed);
  - `libm.so` is a linker script and cannot be `dlopen`ed, hence the `"c"`/`"m"` aliases.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Task 1: prototypes | `27dbb85` | spike | proto.h + five prototypes, `.expected` files, run.sh, README |
| Task 2: SPEC §15, GC rules, notes, roadmap | `3862b8b` | docs | SPEC §4.5/§15 + §3.5/§12/§13 lines, runtime.md section, interop-notes.md, spec-map, docs index, ROADMAP split |
| Task 3: design checkpoint | — | — | approved |

State commits: `8183150` (checkpoint), `ce100f1` (applied). Plan: `cda0356`. The phase commit
follows this summary.

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `tests/spikes/interop/proto.h` | Created | The §15.2 conversions as the generator will emit them, plus print/try helpers |
| `tests/spikes/interop/c_function.c` | Created | `cfunc` wrapper shape, conversions, `cstar_raise`, text results |
| `tests/spikes/interop/extern_call.c` | Created | Library slots, lazy load/resolve, typed pointers, errors (Linux + Windows paths) |
| `tests/spikes/interop/buffer.c` | Created | Typed little- and big-endian access, bounds, C writes in place, pointer stable across GC |
| `tests/spikes/interop/procmem.c` | Created | `proc_open`/read/write/close; Linux child + EPERM probe; Windows build |
| `tests/spikes/interop/gc_stress.c` | Created | A collection inside native calls; `-DPROTO_UNROOTED` mutation |
| `tests/spikes/interop/*.expected`, `run.sh`, `README.md` | Created | Expected output (pids and addresses masked), runner, overview |
| `SPEC.md` | Modified | +§4.5, +§15, cross-reference bullets in §3.5, §12, §13 (378 added lines, 0 removed) |
| `docs/internals/runtime.md` | Modified | New section "Native code and the GC" |
| `docs/design/interop-notes.md` | Created | Decisions, rejected options, prototype results, settled questions, plan split |
| `docs/reference/spec-map.md`, `docs/README.md` | Modified | §15 and §4.5 indexed; new Design section |
| `.paul/ROADMAP.md` | Modified | Phases 12–14 split into 12-01, 13-01, 13-02, 14-01, 14-02 |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| Libraries load at the first call, and a failure raises `OSError` there and is retried | A program can carry per-OS or optional libraries and test them with `try` | No start-up cost; Phase 13 implements the library slot |
| An `extern` block with no file name for this OS compiles; the call raises | Portable programs keep both OSes' blocks | Changed from the first draft (a compile error) before review |
| `"c"`/`"m"` are aliases for `libc.so.6`/`libm.so.6` and `ucrtbase.dll` | `libm.so` is a linker script and can't be `dlopen`ed | Library naming table in §15.4 |
| `/proc/<pid>/mem` open as the Linux permission check | The same refusal point as `OpenProcess` | `proc_open` errors match across OSes |
| Arguments are all checked before any copy | A raise leaks nothing and names the leftmost bad argument | Codegen order rule for Phase 12 |
| The rest of the §15 design | Approved at the checkpoint | Recorded in STATE decisions |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 2 | Prototype correctness; no scope change |
| Scope additions | 1 | Small and useful |
| Deferred | 1 | Planned: Windows runs |

**Total impact:** the plan was executed as written; the additions strengthen AC-1.

### Details

1. **Auto-fixed: output ordering.** `cs_print` buffers separately from stdio, so mixed output came
   out of order. The prototypes print through `proto_show` (`str()` and stdio).
2. **Auto-fixed: pid masking.** A dead child's pid in `no process with id N` wasn't masked; the
   `run.sh` mask now covers `(process|id) N`.
3. **Scope addition: a mutation check in run.sh.** It shows that `gc_stress` detects a missing root.
   It was not in the plan.
4. **Prototype vs. plan wording.** The plan named `LoadLibraryW`; the prototype uses
   `LoadLibraryExW` with `LOAD_LIBRARY_SEARCH_DEFAULT_DIRS`, as the plan's action text specifies.
   `procmem` on Windows opens its own process rather than a child, which keeps it runnable anywhere.
   On Linux, the plan's "EPERM path" is a forked probe that drops to uid 65534 when run as root.

### Deferred Items

- **Running the Windows prototype executables:** in Phase 13's CI job (13-02) or on the Windows PC.
  The expected differences are listed in tests/spikes/interop/README.md.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| No public runtime entry to copy a C string into a GC text | The prototype uses `decode()` plus its own UTF-8 check; `cs_text_from_c` is a Phase 12 task |
| The heap text copy leaks if a C body raises | Documented in runtime.md and the notes as a Phase 12 obligation (unwind-freed scratch list) |

## Next Phase Readiness

**Ready:**
- Phase 12 (12-01, C functions) can be planned straight from SPEC §15.2/§15.3/§15.7 and
  runtime.md; the prototype's wrapper shape is the target for codegen.
- Phases 13 and 14 have prototype code for library slots, buffers and process memory.

**Concerns:**
- Raw-C capture is the first lexer mode that is not token-based; it must keep line and column
  positions exact for `#line`.
- Adding C bodies means clang diagnostics from user code. Today any `gen.c` warning is a bug, so
  that rule must be scoped to generated code.
- Windows behaviour (`WriteProcessMemory` on read-only pages, DLL search) is unverified until CI.

**Blockers:** None. (Publishing v0.4.0 stays open separately and does not block Phase 12.)

---
*Phase: 11-interop-design, Plan: 01*
*Completed: 2026-12-16*
