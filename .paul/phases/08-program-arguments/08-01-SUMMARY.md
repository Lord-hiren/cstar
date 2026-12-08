---
phase: 08-program-arguments
plan: 01
subsystem: front-end (source encoding)
tags: [windows-port, encoding, bom, utf-16, lexer, diagnostics, powershell]

# Dependency graph
requires:
  - phase: 07-bundled-compiler
    provides: "07-02 found the problem: Windows PowerShell 5.1 writes UTF-16, or UTF-8 with a BOM"
provides:
  - "A leading UTF-8 byte-order mark is ignored in every source file (entry, modules, check)"
  - "UTF-16 / UTF-32 source files get one clear error: '<file>: error: source file is UTF-16; save it as UTF-8'"
  - "SPEC §3.1 states the rule; the error table lists both messages"
affects: [08-02 (same branch), Phase 10 (the next preview's packages carry the fix), the Installing guide]

# Tech tracking
tech-stack:
  added: []
  patterns:
    - "Encoding checks live in parse_source, the one door every source passes through, not in the lexer"
    - "A regression case is shown to fail on the previous build (here the 0.4.0-preview.1 driver) before it counts"

key-files:
  created:
    - tests/cases/src_utf8_bom.cst
    - tests/cases/src_utf8_bom_only.cst
    - tests/cases/err_src_bom_column.cst
    - tests/cases/err_src_utf16le.cst
    - tests/cases/err_src_utf16be.cst
    - tests/cases/err_src_utf32le.cst
    - tests/cases/imp_utf8_bom_module.cst
    - tests/cases/err_imp_utf16_module.cst
    - tests/cases/lib/bom_helper.cst
    - tests/cases/lib/utf16_helper.cst
  modified:
    - SPEC.md
    - src/parser.cpp
    - .gitattributes
    - Installing guide.md
    - docs/guide/cli.md
    - CHANGELOG.md

key-decisions:
  - "Messages: 'source file is UTF-16; save it as UTF-8' / '… UTF-32 …', reported against the file without a line"
  - "Only byte-order marks are detected; a U+FEFF later in a file stays an unexpected character"
  - "The Installing guide keeps the 0.4.0-preview.1 behaviour next to the new one (the built packages predate the fix)"

patterns-established:
  - "Test files in a non-UTF-8 encoding are marked -text in .gitattributes"

# Metrics
duration: ~25 min of work (plan commit 2026-12-07 17:41Z → last commit 2026-12-08 04:31Z, across a night)
started: 2026-12-07T17:41:30Z
completed: 2026-12-08T05:02:56Z
description: "Source files with a UTF-8 BOM now work and UTF-16/UTF-32 ones get 'source file is UTF-16; save it as UTF-8', on Linux and Windows; 8 regression cases that fail on 0.4.0-preview.1"
type: Summary
about: "cstar"
---

# Phase 8 Plan 01: Source files the way Windows tools save them — Summary

**Every common way of writing a `.cst` file on Windows now either works or says exactly what to do.** A leading
UTF-8 byte-order mark is ignored. A UTF-16 or UTF-32 file is refused with one line naming the file:
`source file is UTF-16; save it as UTF-8`. Before, it got `unexpected character '�'` at 1:1 and a garbled source
line.

| How `hello.cst` was written (Windows PowerShell 5.1, real Windows 11) | First bytes | 0.4.0-preview.1 | Now |
|---|---|---|---|
| Command Prompt `echo …> hello.cst` | `70 72 69 6e` | runs | runs |
| `Set-Content` | `70 72 69 6e` | runs | runs |
| `Out-File` | `ff fe 70 00` | `unexpected character` | `outfile.cst: error: source file is UTF-16; save it as UTF-8` |
| `>` | `ff fe 70 00` | `unexpected character` | `redirect.cst: error: source file is UTF-16; save it as UTF-8` |
| `Out-File -Encoding utf8` | `ef bb bf 70` | `unexpected character` | **runs** |

| Gate | Result |
|---|---|
| Linux | make warning-free; make test **392/0** (377 cases + 15 checks; 8 new); A/B **368/368** identical vs `869de6e` |
| The new cases on the 0.4.0-preview.1 driver | all 8 **fail**, as regression cases must |
| Windows | make test-windows **377/377** + **7/7** end-to-end |
| Editor / docs | smoke **1363/0**; check_docs **336** links / 0 broken + 53 samples |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: A UTF-8 byte-order mark is ignored | ✅ Pass | Same output for the entry file (`src_utf8_bom`) and a module (`imp_utf8_bom_module`). An error on line 1 is at column 45 after the BOM, not 48, and the quoted line has no BOM (`err_src_bom_column`). BOM + comment only, and a bare BOM: silent, exit 0. `check`: silent, exit 0 |
| AC-2: UTF-16 and UTF-32 files get one clear error | ✅ Pass | LE, BE and UTF-32 LE entry files, and a UTF-16 module (named by its path): exactly one line, exit 1, no `unexpected character`. `check` behaves the same. On Windows too (377/377, and the table above) |
| AC-3: SPEC first, documented, nothing else changed | ✅ Pass | SPEC §3.1 and the error table were written before the code (same commit, edited first). A/B 368/368. cli.md, the Installing guide (note + troubleshooting), CHANGELOG (Unreleased → Fixed) and the counts (392 = 377 + 15) are updated |

## Accomplishments

- **The trap 07-02 found is gone.** PowerShell's `>` gives a message saying what to do, and `Out-File -Encoding utf8`
  simply works.
- **One change, every path.** The check sits in `parse_source`, which the entry file, imported modules and `check`
  all pass through. The lexer, the cache key and every existing message are untouched.
- **The regression cases are proven.** Each of the 8 fails on the 0.4.0-preview.1 driver, with the old
  `unexpected character '�'`.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Plan | `3bf1786` | docs | Plan 08-01 (on the new branch `phase-8-program-arguments`) |
| Task 1: SPEC + parse_source + cases | `eeacf48` | feat | SPEC §3.1 and the error table; BOM skip and UTF-16/32 refusal; 8 cases, 2 fixtures; `.gitattributes` |
| Task 2: docs, counts, gates | `d874eeb` | docs | cli.md, Installing guide, CHANGELOG, counts 392 |

Plan metadata: committed with this SUMMARY.

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `SPEC.md` | Modified | §3.1: the byte-order-mark rule; error table: the two messages |
| `src/parser.cpp` | Modified | `foreign_encoding()`, `parse_text()`; `parse_source` checks the first bytes |
| `.gitattributes` | Modified | `tests/cases/err_src_utf*.cst` and `lib/utf16_helper.cst` are `-text` |
| `tests/cases/` (8 cases + 2 `lib/` fixtures) | Created | The regression set (with `.out`, `.err`, `.exit`) |
| `Installing guide.md` | Modified | The UTF-8 note names the new message and keeps what 0.4.0-preview.1 did; two troubleshooting rows |
| `docs/guide/cli.md` | Modified | The source-encoding rule |
| `CHANGELOG.md` | Modified | Unreleased → Fixed |
| `README.md`, `docs/development/building-and-testing.md`, `docs/guide/getting-started.md` | Modified | Suite counts 392 = 377 + 15 |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| Check in `parse_source`, not the lexer | One place covers the entry file, modules and `check`. The lexer needs no change, and the BOM-stripped text feeds the caret display | Columns are right for free |
| Report UTF-16/32 against the file, without a line | The "line" of a UTF-16 file is garbage to print | A single clean line |
| Keep the 0.4.0-preview.1 behaviour in the Installing guide | The packages in `dist/` predate the fix | The guide stays true for anyone using the preview files |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 0 | — |
| Scope additions | 0 | — |
| Minor | 2 | Test contents adjusted to the "a case starts with a comment" rule |
| Deferred | 0 | — |

**Total impact:** none. The plan was executed as written.

### Minor adjustments

- **`src_utf8_bom_only` holds the BOM and one comment line**, so it can start with the comment that every case
  needs. A bare 3-byte BOM file was checked by hand: silent, exit 0.
- **`err_src_bom_column` puts its explanation in a `/* … */` comment before the bad character**, so the error is
  still on line 1. The bad character is at column 45 after the BOM.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| The session's scratchpad was cleared between sessions (the 07-02 Windows scripts were lost) | The Windows table script was rewritten for 08-01 |

## Next Phase Readiness

**Ready:**
- **08-02 (program arguments and environment builtins)** can start on the same branch. The front end is unchanged
  apart from this one entry check.

**Concerns:**
- **The 0.4.0-preview.1 packages in `dist/` do not have this fix.** A `0.4.0-preview.2` would need a version bump
  and `make dist` (with the portable Linux driver), when you want to share again.
- **A UTF-16 file without a BOM** still gets the old error (rare: PowerShell always writes the BOM).

**Blockers:**
- None

---
*Built with PAUL Framework v1.4 · https://chrisai.cv/skool · https://youtube.com/@chris-ai-systems*
*Phase: 08-program-arguments, Plan: 01*
*Completed: 2026-12-08*
