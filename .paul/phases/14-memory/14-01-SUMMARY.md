---
phase: 14-memory
plan: 01
subsystem: runtime
tags: [buffer, native-interop, cfunc, extern, gc, spec-15.5]

requires:
  - phase: 12-c-functions
    provides: cfunc wrapper (argument checks, hidden <p>_len for bytes, cs_native_line)
  - phase: 13-ffi-extern
    provides: extern typed slots, the ptr immediate, tests/ffi/cstest.c and the .so/.dll builds
provides:
  - the CS_BUFFER heap kind (fixed-length, calloc'd, never moves, freed by the sweep)
  - shadowable builtins buffer(n) and buffer_from(x) (82 builtins)
  - buffer methods read/write, read_T/write_T (10 types, _be for 8), ptr()
  - buffer as a C type (cfunc uint8_t* + <p>_len; extern void*), no copy
affects: [14-02 process memory (read()/write() into buffers), 0.5 release notes]

tech-stack:
  added: []
  patterns:
    - "Typed memory access through byte loops with an explicit order (no type punning, no alignment)"
    - "A shadowable builtin = is_shadowable_builtin_name + hand arity check + builtin_call_text"

key-files:
  created:
    - tests/cases/bi_buffer_{basic,typed,errors,shadow}.*, rt_buffer_uncaught.*
    - tests/cases/cfn_buffer.*, ext_buffer.*, err_buffer_result.*, gc_buffer_{stable,churn}.*
    - tests/cases/lib/buflib.cst
  modified:
    - runtime/cstar_rt.{h,c}, src/{builtins.h,ctypes.h,semantic.cpp,codegen.cpp}
    - SPEC.md §3.5, §5.11.1, §15 status note, §15.5, §15.8
    - tests/ffi/cstest.c, editors/vscode/*, docs/guide/*, docs/internals/runtime.md, CHANGELOG.md

key-decisions:
  - "Buffer index texts name the type: `buffer index out of range` (SPEC §15.8 sentence made exact)"
  - "Buffer method arguments follow the C boundary: bool is not int"
  - "repr(buffer) == display, like ptr"
  - "err_cfn_not_yet deleted (its subject, the interim message, no longer exists)"

patterns-established:
  - "Hidden C lengths are marked used in generated C ((void)<p>_len;)"

duration: ~1 session
started: 2026-12-19
completed: 2026-12-19
description: "The buffer type: CS_BUFFER heap kind, buffer()/buffer_from(), typed little/big-endian access identical to Python struct, and buffer as a no-copy C type in cfunc and extern"
type: Summary
about: "cstar"
---

# Phase 14 Plan 01: The `buffer` type Summary

**`buffer(n)`/`buffer_from(x)` give fixed-length mutable memory with typed `read_T`/`write_T` access (byte-identical to Python's `struct`) that C functions and extern libraries write in place, with stable storage the collector frees.**

## Performance

| Metric | Value |
|--------|-------|
| Duration | one session (plan + apply + unify on 2026-12-19) |
| Tasks | 3 of 3 completed |
| Test cases | 467 → 476 (+10 new, −1 deleted) |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: SPEC example and surface | Pass | bi_buffer_basic runs the §15.5 example verbatim (values as commented); slices/iteration/`in` cross-checked with `bytearray`; bi_buffer_shadow covers parameter, local, loop variable, nested function, global, later top-level function and an imported module's builtin call |
| AC-2: Typed access is exact | Pass | bi_buffer_typed (96 lines, every type and order, unaligned, edge values, f32 rounding/inf, NaN) is byte-identical to an independent `struct` script (`/root/p1401/typed.py`); every error text in bi_buffer_errors (70 checks) |
| AC-3: buffer as a C type | Pass | cfn_buffer (C writes visible, `(void*)b == b.ptr()`, `b_len`), ext_buffer (cst_fill/cst_sum by `buffer` and by `ptr`, TypeError before the load, OSError after), err_buffer_result; the interim message is gone from src, runtime, SPEC, docs, tests and editor |
| AC-4: Stable storage, freed | Pass | gc_buffer_stable: address and contents unchanged over 30 collections with 60 000 churned buffers; a ptr alone does not keep a buffer (collect() > 0) while a reference does (== 0). gc_buffer_churn: peak RSS 9 MB at 20 000, 200 000 and 2 000 000 × 4 KiB (built binary, /usr/bin/time) |
| AC-5: Nothing regresses | Pass | make, make windows sdk warning-free; make test 476/0; smoke 1610/1610; check_docs 64 samples, 370 links; A/B of all earlier cases 0 differences (err_cfn_not_yet deleted rather than differing); buffer cases' gen.c clean under -Wall -Wextra (gc_buffer_stable's only warning is pre-existing issue 12) |

## Accomplishments

- A new runtime value kind wired through every generic path (len, index get/set, slice fast and slow paths, iteration, unpacking, membership, ==, hash, display, repr, truthiness, bytes(), the GC mark and sweep).
- 36 buffer methods dispatched by name parsing (`read_`/`write_` + type + optional `_be`) with exact SPEC §15.8 messages.
- `buffer` accepted as a C type; no interim C type remains (`ctype_not_supported_yet` removed).

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Task 1: SPEC, heap kind, builtins, methods | `eeedcdb` | feat | CS_BUFFER, buffer()/buffer_from(), methods, 5 cases |
| Task 2: buffer as a C type, GC checks | `c9fc3ce` | feat | cfunc/extern conversion, cst_fill/cst_sum, 5 cases, err_cfn_not_yet deleted |
| Task 3: editor, docs, gates | `20a5bf3` | docs | editor docs/grammar/smoke, guides, 80 → 82, CHANGELOG, known issues 11–12 |

Plan metadata: `4a81687` (plan), `859c180` (state after apply).

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| Buffer index errors use the type name (`buffer index out of range`, `buffer indices must be integers, not <t>`) | `cs_norm_index` names the container; SPEC §15.8's "those of bytes" was ambiguous, now exact | Consistent with ivec/fvec |
| A `bool` is not an `int` for buffer methods and `b[i] = v` | Same rule as the C boundary (§15.2) and cstar's bool type (§5.1) | Differs from Python's `bytearray[i] = True` (documented by the error case) |
| Writes check the value before the offset; `read` checks `n` before the range | Mirrors the C wrapper's type-then-range order | Messages name the first problem found |
| `write()` uses memmove | `b.write(o, b)` / overlapping self-copies are well defined | Covered by bi_buffer_basic |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 4 | Essential; no scope creep |
| Scope additions | 1 | The hidden-length warning fix also helps `bytes` |
| Deferred | 2 | Logged as known issues 11 and 12 |

**Total impact:** small, all SPEC-first; no behaviour change for existing programs (A/B 0 diffs).

### Auto-fixed Issues

**1. SPEC example used hex literals** — §3.6 allows decimal literals only, so the §15.5 example would not lex. Now `3735928559` / `16909060` with the hex in comments (`eeedcdb`).

**2. Slice assignment** — the plan's SPEC draft named a runtime TypeError for `b[i:j] = x`, but every slice assignment is the compile error `cannot assign to slice`; SPEC says so (`eeedcdb`).

**3. `repr(buffer)` was empty** — `cs_repr_buf` had no case; buffer now shares ptr's repr == display (`eeedcdb`).

**4. `-Wunused-parameter` on gen.c for an unused hidden `<p>_len`** — pre-existing for `bytes`, new for `buffer`; the generator emits `(void)<p>_len;` before the body's `#line` (`c9fc3ce`, CHANGELOG Fixed).

**5. SPEC §3.5/§5.11.1 counts** — the plan listed only docs for 80 → 82; SPEC also stated "eighty" and was updated first (`20a5bf3`).

### Deferred Items

- Known issue 11: `repr()`/`ascii()` of an `fvec`/`ivec` is empty text (pre-existing).
- Known issue 12: the native-int lane emits an unused `cs_ng_ok_<g>` flag (`-Wunused-variable` under `-Wall`; pre-existing, related to the deferred `cs_nl_` item from 13-01).

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| A/B showed cfn_c_warning stderr differing | Cache artifact (the base side hit its cache, the changed gen.c recompiled); identical with fresh caches |
| Doc sample checksum written by estimate | Computed in Python (1922924640), matches cstar; check_docs passes |

## Next Phase Readiness

**Ready:**
- 14-02 (process memory) can read into and write from buffers (`proc_open(...).read(addr, n)` etc., SPEC §15.6); `cs_carg_buffer` and the method machinery are in place.

**Concerns:**
- Nothing from Phases 11–14 has run on real Windows yet; ext_buffer and cfn_buffer reach Windows through the ordinary suite once the branch is pushed (cstest.dll cross-built here exports all 31 symbols).

**Blockers:**
- None for planning 14-02.

---
*Phase: 14-memory, Plan: 01*
*Completed: 2026-12-19*
