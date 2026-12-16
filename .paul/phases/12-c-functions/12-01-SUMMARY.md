---
phase: 12-c-functions
plan: 01
subsystem: compiler + runtime (native interop)
tags: [interop, cfunc, cinclude, lexer, codegen, "#line", editor]

requires:
  - phase: 11-interop-design
    provides: SPEC §4.5/§15 (approved), the wrapper shape in tests/spikes/interop/c_function.c
provides:
  - cfunc/cinclude end to end for number, bool and None types (SPEC §15.2/§15.3)
  - raw C body capture in the lexer (RawC token) with exact positions
  - src/ctypes.h, the shared §15.2 C type table
  - the wrapper convention (cs_carg_* / cs_cret_u64, cs_native_line) that 12-02 and Phase 13 extend
  - editor support (contextual words, C-body highlighting) and docs/guide/native-interop.md
affects: [12-02 text/bytes + cstar_raise + local headers, 13-01 extern + ptr, 14-01 buffer]

tech-stack:
  added: []
  patterns:
    - "a cfunc is a FuncDecl with a CFuncInfo: calls, arity, values, mangling and pruning reuse the function machinery"
    - "the C body is a static cs_cf_<name> behind #line <n> \"<file.cst>\", then #line back to gen.c"
    - "the wrapper reads the call line from cs_native_line (static call sites store it; cs_call_push stores it for every dynamic call)"
    - "every optimisation analysis that reasons about function bodies must exclude cfuncs (empty cstar body ≠ no effects)"

key-files:
  created: [src/ctypes.h, docs/guide/native-interop.md, tests/cases/cfn_*.cst, tests/cases/err_cfn_*.cst, tests/cases/rt_cfn_*.cst, tests/cases/lib/cfn_mod_{a,b}.cst]
  modified: [src/lexer.{h,cpp}, src/parser.cpp, src/ast.h, src/semantic.cpp, src/codegen.cpp, runtime/cstar_rt.{h,c}, SPEC.md, editors/vscode/*, CHANGELOG.md]

key-decisions:
  - "Call line through a runtime global cs_native_line, not an ABI change"
  - "cfuncs excluded from int-lane twins and the no-raise set"
  - "Interim errors: C type '<t>' is not supported yet; local header '<file>' is not supported yet (SPEC §15 status note)"

patterns-established:
  - "Interim 'not supported yet' errors for SPEC-ahead features, listed in the SPEC status note and removed by the plan that lands them"

duration: one session (not timed)
started: 2026-12-16
completed: 2026-12-16
description: "cfunc and cinclude \"<header>\" compile, check and run with every number type, bool and None: exact §15.2 conversions and §15.8 errors at the call line, C bodies verbatim behind #line, editor and guide support"
type: Summary
about: "cstar"
---

# Phase 12 Plan 01: C functions (number and bool types) Summary

**A cstar program can declare `cfunc name(p: ctype, …) -> ctype:` with a C body and `cinclude "<header>"`,
and call the function like any other. Every number type, `bool` and `None` convert exactly as SPEC §15.2
says, with the §15.8 errors at the cstar call line. clang compiles the body as written and reports its
errors at the `.cst` line.**

## Performance

| Metric | Value |
|--------|-------|
| Duration | one session, 2026-12-16 (not timed) |
| Tasks | 3 of 3 (all auto) |
| Files | 106 changed (+1408/−8); 20 non-test files (+918/−8) |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: C functions with number and bool types run | Pass | cfn_numbers (every type at its limits; f32 values checked against Python's struct round-trip), cfn_bool_none, cfn_values (named args, `f = g`, lists, maps, closures). `build` output == `run` output for cfn_numbers/values/modules |
| AC-2: The argument boundary is exact | Pass | cfn_args_errors (22 messages, leftmost-bad-argument rule, u64/usize results above 2⁶³−1), rt_cfn_arg_range and rt_cfn_dynamic_line (uncaught, call line, exit 1), err_cfn_arity (arity and unknown names are compile errors) |
| AC-3: Declarations are checked at compile time | Pass | 13 err_cfn_*/err_cinclude_* cases, each passing under `check` and `run` with exit 1 and the exact message |
| AC-4: Raw C capture and contextual words | Pass | cfn_c_syntax (comments, C strings with quotes, `#` lines, tabs, braces, blank lines; a runtime error after the bodies on the right line), err_cfn_c_error (clang names `.cst:3:`), cfn_names_still_free (output identical to the 0.4.0 driver) |
| AC-5: Modules, includes and nothing else changes | Pass | cfn_modules (two `cfunc f` in two modules plus the entry's own; `<stdio.h>` once, first-seen order; an unused imported cfunc pruned). make test 427/427; A/B over the 387 earlier cases: 0 differences in stdout, stderr or exit; smoke 1443/1443; check_docs 366 links, 57 samples; `make windows` warning-free |

## Accomplishments

- **The first runnable part of v0.5.** C bodies are compiled by clang with the program's own flags and are
  called through a converting wrapper. A call through the static path costs one store, the argument checks
  and a direct C call.
- **Raw C lexing that keeps every position exact.** The body is one RawC token. Trailing blank lines are
  left to the ordinary lexer, so diagnostics after a body point at the right line (tested).
- **A conversion layer 12-02 and Phase 13 can extend.** That is `src/ctypes.h` with the `cs_carg_*` and
  `cs_cret_u64` helpers. Adding text and bytes means adding cases to the existing switches.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Task 1: front end | `460ba65` | feat | RawC lexing, cfunc/cinclude parsing, §15.8 compile errors, SPEC status note, 13 error cases + names case |
| Task 2: codegen + runtime | `2af2156` | feat | Prelude (includes + C bodies with #line), wrappers, cs_carg_*/cs_cret_u64, cs_native_line, lane exclusions, 10 cases |
| Task 3: editor, docs, changelog | `3652a3a` | docs | NATIVE_DOCS, hover/completion, cfunc-block grammar, snippets, 25 smoke checks, guide page, CHANGELOG |

Plan: `69447f4`. State: `3b27edb` (applied). The UNIFY commit follows this summary.

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `src/ctypes.h` | Created | §15.2 C type table, interim-type predicate, C keyword list |
| `src/lexer.{h,cpp}` | Modified | RawC token; `cfunc IDENT (` detection at line start; verbatim body capture |
| `src/parser.cpp` | Modified | `cinclude`/`cfunc` top-level shapes; the "only allowed at the top level" errors in blocks |
| `src/ast.h` | Modified | CFuncInfo on FuncDecl; CIncludeDecl + TopKind::CInclude |
| `src/semantic.cpp` | Modified | check_cfunc (types, None/bytes/buffer rules, C keywords, empty body); interim local-header error |
| `src/codegen.cpp` | Modified | emit_native_prelude, emit_cfunc_wrapper, call-line store, twin/no-raise exclusions |
| `runtime/cstar_rt.{h,c}` | Modified | cs_native_line, cs_carg_i64/range/u64/f64/f32/bool, cs_cret_u64; cs_call_push stores the line |
| `SPEC.md` | Modified | §15 status note: the step-by-step implementation and the two interim messages |
| `editors/vscode/...` | Modified | contextual docs, completion, hover, grammar, snippets, smoke checks |
| `docs/guide/native-interop.md` | Created | guide with two executed samples |
| `docs/README.md`, `docs/reference/spec-map.md`, `docs/guide/quick-reference.md`, `docs/development/editor-extension.md` | Modified | links, snippet count, editor sync notes |
| `CHANGELOG.md` | Modified | Unreleased → Added: C functions |
| `tests/cases/` | Created | 26 cases (cfn_*, err_cfn_*, err_cinclude_nested, rt_cfn_*) + 2 module fixtures |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| The call line reaches the wrapper through the runtime global `cs_native_line` | The uniform ABI `(bound, env)` carries no line. Changing the ABI would touch every function. Static call sites store the line, and `cs_call_push` stores it for every dynamic path (function values, method dispatch) | 12-02's `cstar_raise` uses the same line. A load in each wrapper, a store at each cfunc call site |
| cfuncs never enter the int-lane twins or the no-raise set | Both analyses read the cstar body, which is empty for a cfunc. The no-raise set made `try` blocks around cfunc calls get elided | Any future analysis over function bodies must check `f->cfunc` |
| Local headers get an interim error | Their cache-key handling is 12-02's scope; compiling them without it would give stale cached programs | Listed in the SPEC status note; 12-02 removes it |
| Header deduplication in codegen | Every module's CInclude item survives pruning anyway; one ordered pass at emission is simpler | modules.cpp unchanged |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 2 | Correctness of `try` around cfunc calls; a mistaken test |
| Scope additions | 2 | A second interim message; a runtime global not named in the plan |
| Deferred | 2 | Windows runs; a stale quick-reference section |

**Total impact:** the plan was executed as written. The additions were needed for correctness, and there was no scope creep.

### Auto-fixed Issues

**1. Correctness: `try` did not catch errors from a cfunc**
- **Found during:** Task 2 (the first end-to-end program)
- **Issue:** try elision starts from "every function is no-raise" and shrinks by scanning bodies. The empty
  cstar body of a cfunc stayed no-raise, so the `try` was compiled away.
- **Fix:** `init_try_elision` never admits a cfunc; `twin_prefilter` skips cfuncs as well.
- **Verification:** cfn_args_errors and cfn_bool_none catch every error inside `try`.
- **Commit:** `2af2156`

**2. Test: column-0 lines inside a C body**
- **Found during:** Task 2 (cfn_c_syntax)
- **Issue:** the first draft of the test had a column-0 comment continuation line and a column-0
  `#define`. By SPEC §15.3 those end the body, and they did.
- **Fix:** the test indents them. The guide page now states the rule.

### Scope additions

- `local header '<file>' is not supported yet`: a second interim message alongside the planned
  `C type '<t>' is not supported yet`. The SPEC status note lists both.
- `cs_native_line` and the store in `cs_call_push`, as described under Decisions.

### Deferred Items

- Running the cfn_* cases on Windows (`make test-windows`): this needs the Windows PC or CI on a pushed branch.
  `make windows` builds without warnings.
- `docs/guide/quick-reference.md` §20 "Not available yet" is stale. It still says Linux is the only target
  and that arguments and environment variables cannot be read, though both have shipped. It was outside this
  plan's scope and is left for a docs pass.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| cstar has no exponent float literals and no `f(*args)` call spread | The tests use `float("1e300")` and per-arity helper functions |
| The JSON rewrite of the grammar reformatted the whole file | Reverted; the rules were inserted as text (+31 lines) |

## Next Phase Readiness

**Ready:**
- 12-02 can add `text`/`bytes` by extending the `CTypeKind` switches in `emit_cfunc_wrapper` and
  `emit_native_prelude`. It then removes the text/bytes part of the interim check and the local-header
  error, and wires the header contents into the cache key.
- `cstar_raise` can use `cs_native_line` (already set on every path) for its line.

**Concerns:**
- Inside a wrapper, `cs_native_line` is valid only until the C body calls back into cstar code. §15.9 rules
  that out (no callbacks in 0.5), but a nested cfunc call from C isn't possible either. Keep this in mind
  for any future callback design.
- clang's diagnostic wording differs between versions (14 in CI's packaged driver, 18 here).
  err_cfn_c_error matches only `.cst:3:` and `error: expected`.
- The "any gen.c warning is a bug" rule still needs its scope narrowed in docs (12-02): C-body warnings
  now reach the user by design.

**Blockers:** None.

---
*Phase: 12-c-functions, Plan: 01*
*Completed: 2026-12-16*
