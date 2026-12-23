---
phase: 19-speed-and-pm
plan: 02
subsystem: runtime
tags: [gc, allocator, size-classes, pages, mmap, wordfreq, ab-runner, asan, stress]

requires:
  - phase: 19-speed-and-pm (19-01)
    provides: the Node.js baseline, hpcbench js variants, bench/run-server.sh, the wordfreq profile
provides:
  - "runtime: GC blocks of at most 512 bytes from 64 KiB size-class pages (contract m2c §1.2 amendment)"
  - "tools/ab/run.py: two-driver A/B runner (cases byte-identical, benchmarks timed)"
  - "a documented collector stress recipe (64 KiB, every safe point, ASan)"
  - "docs/performance/vs-node.md § After 19-02"
affects: [19 speed plans, 19 process manager]

key-files:
  created: [tools/ab/run.py, tests/cases/gc_size_classes.*, tests/cases/gc_slot_reuse.*, tests/cases/gc_closure_cells.*, tests/cases/bi_minmax_range.*]
  modified: [runtime/cstar_rt.c, runtime/cstar_rt_win.c, docs/contracts/m2c-semantics.md, docs/internals/runtime.md, docs/development/benchmarking.md, docs/development/building-and-testing.md, docs/performance/vs-node.md, CLAUDE.md, CHANGELOG.md]

key-decisions:
  - "pages come from mmap/VirtualAlloc, not aligned_alloc; on Linux each is asked for right below the last"
  - "the empty-page cache keeps max(64, pages in use), not a flat 64"
completed: 2026-12-23
---

# Phase 19 Plan 02: Small-block pages Summary

**wordfreq's kernel is 4.74× faster (2.992 → 0.631 s) with less memory (83 → 65 MB) and no change in any program's output; it now beats Node.js as a whole process (1.07×) and reaches 0.90× on the kernel.**

## Acceptance Criteria Results

| Criterion | Status | Evidence |
|---|---|---|
| AC-1 size-class pages | Pass, two deviations | all of libc (memcpy included) is 9.6% of wordfreq (target ≤ 10%, was 42% with the set insert). Deviations 1 and 2 below |
| AC-2 no visible difference | Pass | A vs B, 508 cases: only the two bugs fixed here differ (gc_closure_cells, bi_minmax_range); rt_tcp_refused prints a random port. All 27 benchmark programs identical. collect() probe equal (65 lines; run on the 9ee2979 build). 535/0 tests, smoke 1775/1775, docs 72 samples and 389 links, 0 warnings (make, windows, sdk, -Wall -Wextra with both compilers) |
| AC-3 stress and ASan | Pass | 64 KiB: 0 differences. Every safe point: the three `collect() > 0` lines differ as expected; TIMEOUT gc_ext_ptr and gc_size_classes (60 s). ASan: no report; the "memory grew" lines vanish with the quarantine off. Both planted bugs caught (kind not freed: gc_collect, gc_size_classes, gc_slot_reuse; generation not bumped: gc_slot_reuse). The planted-bug runs were made before the page-allocation change d060f19, which does not touch either path |
| AC-4 speed | Pass | wordfreq 4.74×, io_join 2.14×; every RSS ≤ 1.01× of A; server 1.07× / 1.19× / 1.10× of A. collatz 0.92× in ordinary builds, 1.00× with -falign-functions=64 (code layout). Programs under 10 ms vary by 12%; 600 runs of the smallest: medians 9.01 / 9.09 ms |
| AC-5 recorded | Pass | contract amended first; runtime.md, CLAUDE.md, benchmarking.md, building-and-testing.md, vs-node.md (baseline untouched), CHANGELOG |

## Task Commits

1. A/B runner and GC cases — `e026e2b`
2. Size-class pages, captured cells rooted — `9ee2979`; max/min of a range — `26eb84c`; page allocation — `d060f19`
3. Results and docs — `7dc3ddd`

## Deviations from Plan

1. **Empty pages: max(64, pages in use), not at most 64.** With a flat 64, each sweep returned pages the program faulted back in (73 000 page faults against 19 000; kernel 0.85 s against 0.65 s).
2. **Pages use new `cs_os_page_alloc`/`cs_os_page_free`, not `cs_os_aligned_alloc`/`_free`** (so runtime/cstar_rt_win.c changed too). glibc maps 132 KiB for each aligned 64 KiB request: one mapping per page, with a per-process limit on mappings.
3. **Two older bugs fixed, each with a case:** a function's captured cells were not rooted at its entry safe point (found by the stress builds); `max(range(…))` read an integer as a pointer (found by ASan).
4. tools/ab/run.py builds in parallel and has `--build-timeout`: clang needs minutes for the generated bench/cases programs.

## Deferred / open

- Windows run of this change: waits on a push, with 16–18.
- 19-03 candidates: method dispatch (`cs_call_method`, 12% of wordfreq); instance layout (ptrlist 0.77× / 0.67×, 352 MB); header shrink.
- `python3 tools/hpcbench/run.py --help` starts a full run: it ignores unknown arguments.
