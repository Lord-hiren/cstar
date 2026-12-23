---
phase: 19-speed-and-pm
plan: 03
subsystem: runtime
tags: [instances, shapes, inline-cache, attributes, ptrlist, records, ab-runner, asan, stress]

requires:
  - phase: 19-speed-and-pm (19-02)
    provides: size-class pages, tools/ab/run.py, the collector stress recipe
provides:
  - "runtime: instances hold values only; names in program-wide shapes (contract m2c §1.2 amendment)"
  - "a static cache per attribute site (cs_ic; cs_getattr_lit / cs_setattr_lit are macros)"
  - "hpcbench records workload (cst, js); cases cls_shapes, gc_shapes"
  - "docs/performance/vs-node.md § After 19-03"
affects: [19 speed plans]

key-files:
  created: [tests/cases/cls_shapes.*, tests/cases/gc_shapes.*, tools/hpcbench/records.cst, tools/hpcbench/records.js]
  modified: [runtime/cstar_rt.c, runtime/cstar_rt.h, docs/contracts/m2c-semantics.md, docs/internals/runtime.md, docs/internals/code-generation.md, docs/performance/vs-node.md, docs/performance/optimization.md, docs/performance/README.md, docs/development/benchmarking.md, tools/hpcbench/run.py, tools/hpcbench/README.md, CHANGELOG.md]

key-decisions:
  - "shapes belong to the program, not to a class, and are never freed; site caches compare shape pointers, not ids"
completed: 2026-12-23
---

# Phase 19 Plan 03: Smaller instances Summary

**A two-attribute instance takes 128 bytes instead of 288. `records` is 4.04× faster (226 → 59 MB) and `ptrlist` 1.23× (352 → 196 MB), with no change in any program's output. `ptrlist` still trails Node.js (0.75× kernel and wall), and `records` is now the largest gap (0.29× kernel, 0.54× wall).**

## Acceptance Criteria Results

| Criterion | Status | Evidence |
|---|---|---|
| AC-1 small instances | Pass | 32-byte header + 32 + 2 × 32 = 128 bytes (static assert on the slot offset); the class remembers 2–12 slots; later values in one malloc'd array |
| AC-2 no visible difference | Pass | A vs B, 510 cases: 0 differ (rt_tcp_refused prints a random port); all 28 benchmark programs identical. 537/0 tests, smoke 1775/1775, docs 72 samples and 397 links, 0 warnings (make, windows, sdk, -Wall -Wextra with both compilers) |
| AC-3 stress and ASan | Pass | 64 KiB: 0 differences. Every safe point: only the three documented `collect()` lines; TIMEOUT gc_ext_ptr, gc_size_classes. ASan over all cases: no report. ASan with every safe point was run on a subset of 72 cases: the same three lines; TIMEOUT gc_ext_ptr, gc_size_classes, gc_shapes. Three planted bugs caught: cache ignores the shape (cls_shapes), a computed name not copied (gc_shapes), values past the block not marked (gc_shapes) |
| AC-4 speed | Pass | ptrlist kernel 1.23×, 195.9 MB; records kernel 4.04×; every RSS ≤ 1.02× of A; server 1.05× / 1.13× / 0.98× of A. coll_mixed, mixed and float_loop looked 5–7% slower over 5 rounds; over 15 rounds 1.00× / 0.96× / 0.96×, aligned builds 1.02× / 0.98× / 0.98× |
| AC-5 recorded | Pass | contract amendment, runtime.md, code-generation.md, vs-node.md (100 lines added, none changed), CHANGELOG |

## Task Commits

1. Cases and the records benchmark — `2e56a38`
2. Shapes, compact instances, site caches — `b500f59` (the contract amendment is in the same commit)
3. Results and docs — `ad5db6e`

## Deviations from Plan

1. **Shapes are program-wide, not per class,** and are never freed. The instance keeps its class pointer beside the shape. Limits: 64 names per shape, 256 children per shape, 4096 shapes in all; computed names up to 256 bytes.
2. **Caches compare shape pointers, not ids:** a shape is never freed, so its address is never reused.
3. **src/codegen.cpp did not change:** `cs_getattr_lit` / `cs_setattr_lit` became macros with a static cache per site.
4. **The planted bug "a class does not mark its shapes' names" no longer applies** (shapes own their names). A name that is not copied and values past the block that are not marked replaced it.
5. The kernel times of ptrlist from different sessions do not compare: the old runtime took 1.207 s in the 19-02 session and 1.411 s in this one. Only the same-session A/B is used for the speed-up.

## Deferred / open

- Windows run of this change: waits on a push, with 16–19-02.
- Next speed candidates: `records` against Node.js (0.29×; not profiled yet), method dispatch (`cs_call_method`, 12% of wordfreq in 19-02's profile). A smaller `cs_value` would gain ptrlist about 5% (C model).
- The process manager is still to be planned.
