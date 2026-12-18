---
phase: 12-c-functions
plan: 02
subsystem: compiler + runtime + driver (native interop)
tags: [interop, cfunc, cinclude, text, bytes, cstar_raise, run-cache, "#line", gc]

requires:
  - phase: 12-c-functions
    provides: "12-01: cfunc/cinclude for number/bool/None, the wrapper (cs_carg_*, cs_cret_u64), cs_native_line"
  - phase: 11-interop-design
    provides: SPEC §15 and the leak finding of the c_function.c prototype
provides:
  - text and bytes parameters, text results (SPEC §15.2/§15.3), cs_text_from_c
  - cstar_raise from C bodies, at the cstar call line, without leaking text copies
  - local headers resolved from the naming .cst file and hashed into the run-cache key (recursively)
  - the brace-balance check `cfunc '<f>' has unbalanced braces in its C body` (SPEC §15.8)
  - C diagnostics (incl. the closing brace) at .cst lines
affects: [13-01 extern + ptr, 13-02, 14-01 buffer]

tech-stack:
  added: []
  patterns:
    - "text copies ≤ 63 bytes go to a 64-byte stack buffer; longer ones are GC blocks on the protect stack, popped after the call — a cstar_raise longjmp is cleaned up by the handler's existing protect-depth restore"
    - "the wrapper order is check → copy → call → result → unprotect; collection can only happen while copying"
    - "header key material is appended only when a local header exists, so every other cache key is unchanged"

key-files:
  created: [tests/cases/cfn_{text,bytes,raise,spec_example,local_header,c_warning,braces_in_strings}.cst, tests/cases/gc_cfn_text.cst, tests/cases/rt_cfn_{raise,text_utf8}.cst, tests/cases/err_cfn_{len_clash,braces_extra,braces_missing,c_error_module}.cst, tests/cases/err_cinclude_missing.cst, tests/cases/lib/{cfn_hdr.h,cfn_hdr_inner.h,cfn_hdr_mod.cst,hdr/cfn_mod_hdr.h,cfn_raise_mod.cst,cfn_bad_mod.cst}]
  modified: [runtime/cstar_rt.{h,c}, src/{ctypes.h,ast.h,semantic.cpp,codegen.cpp,modules.h,modules.cpp,main.cpp}, tests/run_tests.sh, SPEC.md, docs/guide/native-interop.md, docs/internals/{code-generation,runtime}.md, docs/design/interop-notes.md, docs/development/building-and-testing.md, editors/vscode/{src/extension.js,test/smoke.js}, CHANGELOG.md, CLAUDE.md]

key-decisions:
  - "Long text copies are protected GC blocks, not malloc + a scratch list"
  - "cstar_raise: NULL/unknown class → RuntimeError, NULL message → empty, invalid UTF-8 → U+FFFD"
  - "`<p>_len` clash reuses `duplicate parameter` (no new message)"
  - "Local headers emitted by absolute path, deduplicated by resolved path, first-seen order with system headers"

patterns-established:
  - "A warning located in gen.c is a generator bug; a warning naming a .cst file belongs to the program's C body"

duration: two sessions (2026-12-16 task 1, 2026-12-18 tasks 2–3; not timed)
started: 2026-12-16
completed: 2026-12-18
description: "C functions complete: text and bytes cross the C boundary exactly, cstar_raise raises at the call line without leaks, local headers key the run cache, and C diagnostics (incl. the new brace check) name .cst lines"
type: Summary
about: "cstar"
---

# Phase 12 Plan 02: text, bytes, cstar_raise, local headers, C diagnostics Summary

**SPEC §15.3 is complete. The §15.3 example (`count_byte(b"banana", 97)`, `greet("cstar")`) runs as written.
C bodies take `text` and `bytes`, return `text`, and raise cstar exceptions with `cstar_raise`, and none of
this leaks. `cinclude "file.h"` works for local headers, and those headers key the run cache. Every C
diagnostic names a `.cst` line. Only `ptr` (13-01) and `buffer` (14-01) still give the interim error.**

## Performance

| Metric | Value |
|--------|-------|
| Duration | two sessions, 2026-12-16 and 2026-12-18 (not timed) |
| Tasks | 3 of 3 (all auto) |
| Files | 73 changed (+1150/−79); 19 non-test files (+573/−70) |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: text and bytes cross the boundary exactly | Pass | cfn_text (ASCII, multi-byte, slices, empty, ≥ 64 B, a reused static result buffer, NULL → None), cfn_bytes (embedded NULs, empty, `<name>_len`), cfn_spec_example prints `3` and `hello, cstar`; `build` == `run` |
| AC-2: text and bytes errors are the §15.8 errors, in order | Pass | cfn_text/cfn_bytes catch TypeError/ValueError with the exact messages, leftmost bad argument first; rt_cfn_text_utf8 (uncaught invalid UTF-8 result, call line, exit 1); err_cfn_len_clash (`duplicate parameter 'd_len'`); the bytes-result compile error unchanged |
| AC-3: cstar_raise at the call line, no leak | Pass | cfn_raise (named, unknown and NULL classes, NULL and invalid UTF-8 messages, direct, through a function value, in try/except/finally, from a module via lib/cfn_raise_mod.cst); rt_cfn_raise prints `rt_cfn_raise.cst:9: runtime error: too big`; gc_cfn_text: 0 mismatches under heap churn, 200 000 raises with a 1 KiB argument, resident memory flat. The leak check fails against a temporary malloc variant, so it really measures the leak |
| AC-4: Local headers resolve and key the run cache | Pass | cfn_local_header (entry + a module in another folder + a nested `#include "inner.h"`), err_cinclude_missing (`cannot find header`), new CLI check `header_cache` (editing the header or inner.h recompiles); cache-key material identical over the 419 earlier cases |
| AC-5: C diagnostics at .cst lines, no regression | Pass | err_cfn_braces_extra/missing, cfn_braces_in_strings (strings, char literals, comments not counted), cfn_c_warning (shift count at `.cst:3:`, missing return at `.cst:7:`, exit 0), err_cfn_c_error_module (names `cfn_bad_mod.cst:3:`); A/B over 411 earlier cases against the 12-01 driver: 0 differences; make + make windows warning-free |

## Verification (re-run at UNIFY, 2026-12-18)

- `make`: warning-free. `make test`: **443 passed, 0 failed** (426 cases + 17 CLI checks).
- `node editors/vscode/test/smoke.js`: **1446/1446**.
- `python3 tests/check_docs.py`: **366 links, 0 broken; 59 samples passed, 1 skipped (no-run)**.
- From APPLY: A/B 411 earlier cases, 0 diffs; cache-key material identical over 419 cases; `make windows`
  warning-free; gen.c inspected for cfn_text and cfn_local_header.

## Accomplishments

- **C functions are usable for real tooling.** C code can parse bytes, build text and report errors as cstar
  exceptions. This was the purpose of Phase 12.
- **The Phase 11 leak gap is closed without new unwind machinery.** Long text copies live in protected GC
  blocks, and the existing protect-depth restore in every handler releases them when `cstar_raise` longjmps.
- **Local headers are safe with the run cache.** The key covers the headers and every local header they reach,
  and programs without local headers keep their exact key.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Task 1: text/bytes, cs_text_from_c, cstar_raise | `a81665c` | feat | Runtime helpers, wrapper conversions, prelude `cstar_raise`, `<p>_len` clash, SPEC, 8 cases + module fixture |
| Task 2: local headers, brace check, .cst diagnostics | `7a29510` | feat | Header resolution + recursive hashing, `cannot find header`, brace check, closing-brace `#line`, header_cache CLI check, 8 cases + fixtures |
| Task 3: docs, editor, changelog, gates | `0215bc4` | docs | Guide (runnable samples), code-generation/runtime/interop-notes, hovers + smoke, CHANGELOG |

Plan: `a05ea6e`. State: `67f48b2` (applied). The UNIFY/transition commit follows this summary.

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `runtime/cstar_rt.{h,c}` | Modified | `cs_text_from_c`, `cs_cret_text`, text/bytes argument helpers, protected long copies, `cstar_raise` support |
| `src/ctypes.h` | Modified | text/bytes leave the interim set |
| `src/codegen.cpp` | Modified | bytes → pointer + `<name>_len`, `cstar_raise` in the prelude, local includes by absolute path, closing `}` `#line` |
| `src/semantic.cpp` | Modified | `<p>_len` clash, brace-balance check, interim local-header error removed |
| `src/modules.{h,cpp}`, `src/ast.h` | Modified | header resolution from the naming file, recursive local-header blob |
| `src/main.cpp` | Modified | header blob joins the cache key only when non-empty |
| `tests/run_tests.sh` | Modified | `header_cache` CLI check |
| `SPEC.md` | Modified | status note, §15.3 sentences (U+FFFD, `<p>_len`, nested headers), §15.8 brace message |
| `docs/…`, `editors/vscode/…`, `CHANGELOG.md` | Modified | as listed in Task 3 |
| `CLAUDE.md` | Modified | 17 CLI checks (Task 2); gen.c-warning rule scoped (at UNIFY, see Deviations) |
| `tests/cases/` | Created | 16 cases + 6 fixtures |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| Protected GC blocks for long text copies | No malloc and no scratch list: the handler already restores the protect depth | Nothing to free on raise; the same scheme serves Phase 13 externs |
| `cstar_raise` never replaces its own exception (NULL → RuntimeError/empty, bad UTF-8 → U+FFFD) | A raise must not turn into a different error | One SPEC §15.3 sentence |
| Header key material only when present | Keeps every existing cache key byte-identical | Verified over 419 cases |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 1 | A missed doc line, fixed at UNIFY |
| Scope additions | 0 | — |
| Deferred | 1 | Windows runs (carried over) |

**Total impact:** the plan was executed as written. One doc line was missed during APPLY.

### Auto-fixed Issues

**1. Docs: CLAUDE.md's gen.c-warning rule was not scoped**
- **Found during:** UNIFY (plan Task 3 asked for it; APPLY only updated the CLI-check count there)
- **Fix:** "Any clang warning located in `gen.c` is a bug in the generator; a warning that names a `.cst` file
  comes from a `cfunc`'s C body and belongs to the program." This matches code-generation.md.
- **Commit:** the UNIFY commit

### Deferred Items

- Running the cfn_* cases on Windows (`make test-windows` or CI on a pushed branch). This is carried over from 12-01.
- The stale "Not available yet" in quick-reference.md §20 is carried over from 12-01 and was out of scope.

## Issues Encountered

None recorded beyond the above.

## Next Phase Readiness

**Ready:**
- Phase 13 (extern + ptr) can reuse the whole conversion layer: text/bytes helpers, protected copies,
  `cs_native_line` and `cstar_raise` semantics. Libraries load through typed pointers, and the same wrapper
  shape applies.
- Only the `ptr`/`buffer` branch of the interim check remains.

**Concerns:**
- Warnings from C bodies are not replayed on a run-cache hit (documented in the guide).
- clang wording differs between versions (14 in CI's packaged driver, 18 here). The warning and error cases
  match only `.cst:<line>:` and short fragments.
- cfn_* cases still haven't run on Windows.

**Blockers:** None.

---
*Phase: 12-c-functions, Plan: 02*
*Completed: 2026-12-18*
