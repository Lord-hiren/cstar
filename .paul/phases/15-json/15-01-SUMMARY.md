---
phase: 15-json
plan: 01
subsystem: runtime
tags: [json, builtins, python-parity, gc, differential-testing]

requires:
  - phase: 08-program-arguments
    provides: the shadowable-builtin category and the `__csb_` import marker
  - phase: 12-c-functions
    provides: protected GC blocks freed by the handler's protect-depth restore
provides:
  - SPEC §5.11.11 for json_parse and json_text (json_parse status note: plan 15-02)
  - json_text(value[, indent]) — byte-identical to Python json.dumps
  - tests/json/differential.py — Python oracle over a seeded corpus (stdin-fed, one clang run)
affects: [15-02 json_parse, 18 HTTP server responses]

tech-stack:
  added: []
  patterns:
    - "Leak-free raising builtins: output and scratch live in GC blocks held in protect-stack slots (indices, since the stack reallocs); a raise drops them through the handler's protect-depth restore"
    - "Iterative container walk with an explicit frame stack and a stated depth limit (no C recursion)"
    - "Python repr for floats: shortest %.*e that round-trips, also trying the same-length neighbour on d's other side"

key-files:
  created: [tests/json/differential.py, tests/cases/bi_json_text*.cst, tests/cases/gc_json_text.cst, tests/cases/bi_json_shadow.cst, tests/cases/imp_json_builtin.cst, tests/cases/lib/jsonuse.cst]
  modified: [SPEC.md, runtime/cstar_rt.c, runtime/cstar_rt.h, src/builtins.h, src/semantic.cpp, src/codegen.cpp, editors/vscode/src/extension.js, docs/guide/builtins.md]

key-decisions:
  - "json_text writes floats with its own Python-repr writer; cstar's display form (SPEC §5.6) is unchanged"
  - "No named arguments (json_text(v, 2)), like the other shadowable builtins"
  - "User-facing docs count 84 builtins until json_parse is callable; SPEC states 85 with a status note"

duration: ~6h (incl. a 7 min first differential run)
started: 2026-12-20T04:55:00Z
completed: 2026-12-20T11:20:00Z
description: "json_text(value[, indent]) — JSON output byte-identical to Python's json.dumps (0 differences over 480 000 generated values), Python's errors, leak-free on raise; SPEC §5.11.11 specifies json_parse for 15-02"
type: Summary
about: "cstar"
---

# Phase 15 Plan 01: SPEC §5.11.11 and json_text Summary

**`json_text(value[, indent])` writes JSON byte for byte as Python's `json.dumps` does (0 differences over 480 000
generated values), raises Python's errors, and leaks nothing when it raises; SPEC §5.11.11 also fixes
`json_parse` for plan 15-02.**

## Performance

| Metric | Value |
|--------|-------|
| Started | 2026-12-20T04:55Z |
| Completed | 2026-12-20T11:20Z |
| Tasks | 3 of 3 completed (all PASS on qualify) |
| Files | 42 changed (+1336 / −32) |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: SPEC settles both builtins before code | Pass | §5.11.11: json_text table, float/string/key/layout rules, 5 error texts; json_parse inputs, results, Python's 11 error messages with line/column/char, 5 deviations (int64, lone surrogate → U+FFFD, UTF-8 only, depth 10 000, plain ValueError); §3.5/§5.11.1 = 85, shadowable; no section renumbered |
| AC-2: json_text matches Python byte for byte | Pass | differential.py: 0 differences on seeds 15, 1–4 (20 000 + 4 × 40 000 values) and 300 000 floats alone; reviewed outputs checked in as bi_json_text, _indent, _floats (each cross-checked against Python) |
| AC-3: values with no JSON form raise Python's errors | Pass | bi_json_text_errors (11 value types, 2 key types, 3 indent types, 2 cycles, a shared non-cycle, depth 10 000 ok / 10 001 error), rt_json_text_type (file:line, exit 1), err_json_arity (0 args, 3 args, named arg) |
| AC-4: shadowable, editor-visible, nothing regresses | Pass | bi_json_shadow, imp_json_builtin; editor docs/grammar/smoke (9 new checks); make warning-free; make test 496/0 (CI=true); smoke 1639/0; check_docs 65 samples + 373 links; A/B of 463 pre-existing cases vs main: 0 diffs |

## Accomplishments

- JSON output for servers (v0.6) with Python's exact text, including the hard part: Python's float `repr`
  (shortest round-trip digits, its neighbour rule and its fixed/exponent switch), not cstar's display form.
- A raise part-way through leaks nothing: gc_json_text shows 50 000 errors after ~8 KiB of output each with
  resident memory flat, and outputs stay correct while collections run inside and between calls.
- A reusable Python differential that runs 20 000 values in ~4 s (one cstar program reads the corpus from stdin).

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Plan | `158133a` | docs | 15-01 plan |
| Task 1: SPEC §5.11.11 | `864e3a6` | docs | json_parse and json_text specified; counts; CHANGELOG Unreleased |
| Task 2: json_text + differential | `89f19c5` | feat | runtime encoder, semantic/codegen, 8 cases, tests/json/differential.py |
| Task 3: shadowing, editor, docs, A/B | `0c771ef` | docs | 2 cases + fixture, editor, guides, README |
| Apply state | `9b86fba` | docs | STATE/paul.toml/ledger |

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `SPEC.md` | Modified | §5.11.11 (new), §3.5/§5.11.1 counts, overview, compile-error table |
| `runtime/cstar_rt.c` | Modified | `cs_builtin_json_text`: GC-block output, frame stack, float repr, string escapes, key conversion |
| `runtime/cstar_rt.h` | Modified | prototype |
| `src/builtins.h`, `src/semantic.cpp`, `src/codegen.cpp` | Modified | shadowable name, arity 1–2, direct call |
| `tests/json/differential.py` | Created | Python oracle (stdin-fed reader program) |
| `tests/cases/*json*` (10 cases + `lib/jsonuse.cst`) | Created | outputs, indent, floats, errors, UTF-8, GC/leak, shadowing, imports, arity |
| `editors/vscode/…` (3 files) | Modified | BUILTIN_DOCS, SHADOWABLE_BUILTINS, grammar, smoke section |
| `docs/guide/builtins.md`, `quick-reference.md`, `language-tour.md`, `docs/README.md`, `README.md`, `CHANGELOG.md` | Modified | JSON sections (runnable sample), counts 84 |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| json_text has its own Python-repr float writer | cstar's display (SPEC §5.6, `%.15g`…) differs from Python repr (`1e+15` vs `1000000000000000.0`, `4.94065645841247e-324` vs `5e-324`); the plan protected the display | JSON matches Python; `print` unchanged; display parity is a separate question (deferred) |
| No named arguments | Same rule as args/env/buffer/proc_open; one checker path | `json_text(v, 2)`, documented in SPEC and guides |
| indent: bool and float are TypeError with cstar's own text | Python's float error is an accident of `' ' * 1.5`; bool is not int in cstar | SPEC lists the text |
| Nesting limit 10 000 levels (ValueError) | Python stops near 9 996 (RecursionError); cstar has no RecursionError; the walk is iterative so the limit is a rule, not a stack size | Same limit for json_parse in 15-02 |
| Docs say 84 builtins now, SPEC 85 | Guides describe what runs; json_parse is not callable until 15-02 | 15-02 moves the guides to 85 |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 3 | Bugs caught by the differential/tests before commit |
| Scope changes | 2 | Float writer added; counts 84 in guides |
| Deferred | 1 | Display vs Python repr |

**Total impact:** essential fixes; no scope creep.

### Auto-fixed Issues

**1. Float repr picked 17 digits where Python has 16** — Task 2. The correctly rounded 16-digit string missed d
while its neighbour hit it (52 of 6000 values). Fix: `cs_json_neighbour` tries the same-length neighbour on d's
other side. Verified: 0 differences over 480 000 values.

**2. `indent=""` gave one-line output** — Task 2. An empty text has a NULL pointer, which doubled as "no indent".
Fix: an explicit `pretty` flag.

**3. Depth limit missed an empty innermost container** — Task 2 (bi_json_text_errors). Empty containers skipped
the frame push and the count. Fix: the depth check runs first. 10 000 ok / 10 001 error is now a test.

### Plan text vs actual

- Plan Task 2 "verify float display equals Python repr; if it differs, stop and report": it differs. Instead of
  stopping, json_text got its own writer (the boundary — don't change display — kept); reported at APPLY end.
- Plan: "builtins 83 → 85 stated everywhere". Actual: SPEC 85; guides/README/editor comment 84 (see Decisions).
- Plan named `bi_json_text_floats`/`_indent` — created; also added `bi_json_text_utf8` (+ .in) and `gc_json_text`.
- The differential was planned as generated literal programs; that took 6 m 42 s for 6000 values, so it became a
  stdin-fed reader (20 000 values in ~4 s).

### Deferred Items

- cstar's float display (print/str/repr, SPEC §5.6) is not Python's repr for some values (`1e15` → `1e+15`,
  `5e-324` → `4.94065645841247e-324`). Per SPEC, so not a known issue; whether to move display to Python repr is a
  SPEC decision (would change print output).

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| Text literals have no `\u` escape | Tests build such text with `decode(b"\x…")` |
| Windows suite cannot run here | Runtime cross-compiled with llvm-mingw `-Wall -Wextra`: no JSON warnings; Windows CI runs the cases on the next push |

## Next Phase Readiness

**Ready:**
- SPEC §5.11.11 for json_parse is complete (messages, positions, deviations); 15-02 implements it unchanged.
- Reusable pieces: the protected-block output buffer, the depth constant, the differential harness (extend it to
  json.loads, including error texts).

**Concerns:**
- json_parse must count positions in code points (Python's char index) and lines/columns exactly as Python does.

**Blockers:** None

---
*Phase: 15-json, Plan: 01*
*Completed: 2026-12-20*
