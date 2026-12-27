---
phase: 22-new-and-publishing
plan: 02
subsystem: errors
tags: [runtime errors, imports, packages, codegen, known issue 13]

requires:
  - "14.x imports: SourceLoc.file is the canonical path of an imported file"
provides:
  - "SPEC §9.3: a runtime error names the file that its line belongs to"
  - "Program::files, Emitter::at(loc), cs_source_files, cs_line_file: one number for file and line"
affects: [release of 0.7, any plan that emits a line number or prints an error place]

key-files:
  created: [tests/cases/imp_rt_*, tests/cases/lib/imp_rt_mod.cst, tests/cases/lib/imp_rt_deep.cst, tests/cases/lib/imp_rt_top.cst]
  modified: [SPEC.md, docs/contracts/m1-semantics.md, src/ast.h, src/parser.cpp, src/modules.cpp, src/codegen.cpp, runtime/cstar_rt.h, runtime/cstar_rt.c, tests/run_tests.sh, tests/pkg/run.sh, docs/guide/cli.md, docs/internals/code-generation.md, docs/internals/runtime.md, docs/reference/known-issues.md, docs/development/building-and-testing.md, CLAUDE.md, CHANGELOG.md]

key-decisions:
  - "Your answer: an imported file is named by its full path, as in compile errors; a program made by cstar build contains these paths"
  - "The lines of all files are counted in one row, so the line argument that every runtime call has also says the file"
completed: 2026-12-27
description: "An uncaught error in an imported file or package names that file, at no cost while a program runs"
type: Summary
about: "cstar"
---

# Phase 22 Plan 02: the file name of errors in imported files Summary

**An uncaught error in an imported file or package names that file by its full path, not the program's own file. Known issue 13 is closed. Verified on Linux; the Windows build has no warnings and has not run.**

## Acceptance Criteria Results

| Criterion | Status | Evidence (Linux) |
|---|---|---|
| AC-1 the right file and line | Pass | 10 cases: function, method, loop, unassigned local, top-level code, cfunc (raise and argument), extern, a file imported by an imported file, HTTP. pkg_lock: an installed package. runtime_error_file: the whole line, with `run`, with another path and from a built program |
| AC-2 the program's own file as before | Pass | imp_rt_callback; imp_rt_own (an error on the file's last line, which has no line break) |
| AC-3 the place belongs to the exception | Pass | imp_rt_made, imp_rt_reraise, imp_rt_http |
| AC-4 nothing else changes | Pass | A/B 528 cases: 12 differ, all of them new, only in the file name (rt_tcp_refused varies under either driver). gen.c identical for all 385 programs without imports; in the 41 with imports only numbers, the table and its call differ |

- Gates: CI=true make test 583/0 (twice, the second time on the final files); smoke 1786/0; docs 446 links, 72 samples, 36 commands; make and make windows without warnings.
- All 14 new cases under ASan/UBSan: no report.
- Before the fix 12 of the 14 new cases failed, and the two AC-2 cases passed. runtime_error_file and the new line in pkg_lock fail on the old driver too.
- Planted bugs, 4 caught: a raw line in a generator call, two files swapped, a printing place left as it was, no room after a file's last line.

## Task Commits

- The rule, the fix, the cases and the docs: `1059504`
- State: `1751071`

## Found on the way

1. **A global variable named `roots` does not compile** (`redefinition of 'cs_g_roots'`): the generated table of globals has the same name. Older than this plan. Known issue 14.
2. **A planted bug that was none.** A first number one too low changes nothing, because there is a spare line between files. What matters is a file's last line; imp_rt_own had no such case until its last line break was removed.

## Deviations from Plan

1. **One commit for the three tasks,** not one each.
2. **Files outside the plan:** src/parser.cpp (counts a file's lines), docs/guide/cli.md (a built program contains the paths of imported files), test counts in CLAUDE.md and building-and-testing.md.
3. **No new pkg_* check:** the package error is part of pkg_lock.

## Deferred / open

- The new cases and pkg_lock on Windows: next push. runtime_error_file is only in the Linux harness.
- Known issue 14: small, any codegen plan.
