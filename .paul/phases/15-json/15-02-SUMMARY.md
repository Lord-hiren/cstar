---
phase: 15-json
plan: 02
subsystem: runtime
tags: [json, builtins, python-parity, parser, gc, differential-testing]

requires:
  - phase: 15-json (15-01)
    provides: SPEC §5.11.11, the protected-block scratch pattern (cs_jout), CS_JSON_MAX_DEPTH, tests/json/differential.py
provides:
  - json_parse(source) — Python 3.12 json.loads values, messages and positions (SPEC §5.11.11)
  - a json.loads differential (valid, broken and round-trip documents)
  - 85 builtins, seven shadowable, in SPEC, guides, README and editor
affects: [16 TCP sockets, 18 HTTP server (request bodies, error replies)]

tech-stack:
  added: []
  patterns:
    - "The GC protect stack as the parse stack: open containers and pending keys are pushed on it, so they are rooted and a raise drops them (no separate unwind)"
    - "Byte offsets while parsing; code-point line/column/char computed only when raising"
    - "Mirror the reference scanner's control flow (CPython's C scanner) so error positions match by construction"

key-files:
  created: [tests/cases/bi_json_parse*.cst, tests/cases/rt_json_parse_error.cst, tests/cases/gc_json_parse.cst]
  modified: [runtime/cstar_rt.c, runtime/cstar_rt.h, SPEC.md, src/builtins.h, src/semantic.cpp, src/codegen.cpp, tests/json/differential.py, editors/vscode/src/extension.js, docs/guide/builtins.md]

key-decisions:
  - "Bytes input skips a leading UTF-8 BOM (Python's utf-8-sig detection); a text that starts with one raises Python's BOM error"
  - "SPEC deviation 6: invalid UTF-8 bytes in a text argument count as one character each and become U+FFFD inside strings"
  - "Messages are Python 3.12's; 3.13's `Illegal trailing comma` is noted in SPEC and skipped by the differential"

duration: ~2h45m
started: 2026-12-20T11:45:00Z
completed: 2026-12-20T14:30:00Z
description: "json_parse(source) — JSON text/UTF-8 bytes to cstar values with Python 3.12 json.loads results, error messages and positions (0 differences over 5 × 60 000 generated cases), leak-free on error; 85 builtins"
type: Summary
about: "cstar"
---

# Phase 15 Plan 02: json_parse Summary

**`json_parse(source)` reads JSON text or UTF-8 bytes into maps, lists, text, ints, floats, bools and `None`
exactly as Python 3.12's `json.loads` does: same values, same error messages, same line/column/char
positions (0 differences over 5 seeds × 20 000 values + 20 000 valid + 20 000 broken documents), apart from
SPEC §5.11.11's six deviations. Phase 15 is complete: cstar reads and writes JSON.**

## Performance

| Metric | Value |
|--------|-------|
| Started | 2026-12-20T11:45Z |
| Completed | 2026-12-20T14:30Z |
| Tasks | 3 of 3 completed (all PASS on qualify) |
| Files | 36 changed (+1199 / −88) |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: valid JSON gives Python's values | Pass | bi_json_parse (50 documents, generated and compared with json.loads: byte-identical); differential "valid" 5 × 20 000 docs (random whitespace, escapes incl. upper-case hex and `\/`, surrogate pairs, number spellings `%.17e`/`%.20f`, repeated keys, text and bytes) and "dumps" round trips 5 × 20 000: 0 differences |
| AC-2: invalid JSON raises Python's error at Python's position | Pass | bi_json_parse_errors (53 documents, every SPEC message, multi-line and non-ASCII positions: byte-identical to json.loads); differential "broken" 5 × 20 000 mutated docs: 0 differences, every message represented; rt_json_parse_error (file:line, exit 1); TypeError in bi_json_parse_deviations |
| AC-3: deviations as SPEC states, nothing leaks | Pass | bi_json_parse_deviations (+ .in): int range both signs at the ±2⁶³ edges, lone surrogates → U+FFFD, bytes UTF-8 only with byte offsets, BOM skipped in bytes, depth 10 000 ok / 10 001 error (arrays and maps), invalid text bytes; gc_json_parse: 300 parses with collections in between all intact, 50 000 errors after ~8 KiB partial results with resident memory flat |
| AC-4: shadowable, editor-visible, 85, no regressions | Pass | bi_json_shadow / imp_json_builtin extended; err_json_arity (0 args, 2 args, named); editor docs/grammar + 9 smoke checks; no stale 84/six left; make warning-free; runtime clean under -Wall -Wextra natively and with llvm-mingw; CI=true make test 501/0; smoke 1648/0; check_docs 66 samples + 373 links; A/B of 473 pre-existing cases vs the 15-01 driver: 0 differences |

## Accomplishments

- JSON input for the v0.6 server: request bodies parse with the exact errors a Python service would return.
- A parser whose error positions match CPython's by construction (same scan order), checked against json.loads
  on 300 000 generated documents, with a planted off-by-one proving the oracle catches errors (449 differences).
- No new leak or unwind machinery: the protect stack doubles as the parse stack.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Plan | `16de692` | docs | 15-02 plan |
| Task 1: SPEC, runtime, compiler, cases | `e1a2c67` | feat | cs_builtin_json_parse; cs_utf8_invalid_at; arity/codegen; 5 new cases + err_json_arity |
| Task 2: differential | `9e9a637` | test | PARSER program, documents/mutations, deviation handling, per-message counts, round trips |
| Task 3: shadowing, editor, docs | `8366a9d` | docs | cases, editor, guides, README at 85 |
| Apply state | `ed841c3` | docs | STATE/paul.toml/ledger |

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `runtime/cstar_rt.c` | Modified | `cs_builtin_json_parse` (iterative; string/number scanners; `cs_jp_fail` positions); `cs_utf8_valid` now wraps `cs_utf8_invalid_at` (same result) |
| `runtime/cstar_rt.h` | Modified | prototype |
| `src/builtins.h`, `src/semantic.cpp`, `src/codegen.cpp` | Modified | shadowable name, arity 1, direct call |
| `SPEC.md` | Modified | status note removed; BOM in bytes; 3.12 messages; `<digits>` as written; deviation 6 |
| `CHANGELOG.md` | Modified | JSON entry covers json_parse |
| `tests/json/differential.py` | Modified | json.loads checks (valid, broken, round trip), `--only` |
| `tests/cases/bi_json_parse{,_errors,_deviations}`, `rt_json_parse_error`, `gc_json_parse` | Created | values, errors, deviations, uncaught, GC/leak |
| `tests/cases/err_json_arity`, `bi_json_shadow`, `imp_json_builtin`, `lib/jsonuse.cst` | Modified | json_parse arity, shadowing, module calls |
| `editors/vscode/…` (3 files) | Modified | BUILTIN_DOCS, SHADOWABLE_BUILTINS, grammar, smoke section |
| `docs/guide/builtins.md`, `quick-reference.md`, `language-tour.md`, `docs/README.md`, `README.md` | Modified | JSON section with a runnable json_parse sample; 85 / seven |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| Skip a UTF-8 BOM at the start of bytes input | Python's `json.loads(bytes)` decodes with utf-8-sig; a text with a BOM still raises (as Python) | SPEC sentence; positions count after the BOM |
| Deviation 6 (invalid UTF-8 in text input) | cstar text from `input()`/files can hold such bytes; same rule as len() and json_text | SPEC item; tested by .in |
| Python 3.12 messages are the reference | Local and CI Python are 3.12; 3.13 changed the trailing-comma message and its position | Differential skips 3.13-only messages |
| TypeError names `None` as "None" | Matches the 11 existing `got None` messages | — |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 1 | Test harness only |
| Scope additions | 2 | Two SPEC sentences beyond the plan's list (BOM in bytes, `<digits>` wording) |
| Deferred | 0 | — |

**Total impact:** none on behaviour beyond what SPEC now states; no scope creep.

### Auto-fixed Issues

**1. Round trip of non-JSON indents** — Task 2. `json.dumps(v, indent="--")` is not JSON, so reading it back
failed on both sides and aborted the run. Fix: the round trip prints the error on both sides and compares it
(more coverage: multi-line error positions). Commit `9e9a637`.

### Plan text vs actual

- Plan: "new mode selectable by argument" → `--only dumps|parse` (default both).
- cstar has no `text * int`, so the nesting tests build input with a small helper; list literals take no
  trailing comma (the case generator was adjusted).
- SPEC also gained "bytes input may start with a UTF-8 BOM, which is skipped" and "`<digits>` — the number as
  written, sign included" (both match the implementation and Python).

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| Windows suite cannot run here | Runtime cross-compiled with llvm-mingw `-Wall -Wextra`: 0 warnings; Windows CI runs the cases on the next push |

## Next Phase Readiness

**Ready:**
- JSON in and out with Python's exact behaviour: the body format for the HTTP server (Phase 18).
- The differential harness pattern (stdin-fed single program, mutations, deviation filters) for future parity work.

**Concerns:**
- Phase 16 (TCP sockets) and 17 (event loop) are marked "Research: Likely" — epoll/IOCP vs libuv needs a
  decision before planning.

**Blockers:** None

---
*Phase: 15-json, Plan: 02*
*Completed: 2026-12-20*
