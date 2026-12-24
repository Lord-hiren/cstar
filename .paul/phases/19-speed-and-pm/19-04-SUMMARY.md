---
phase: 19-speed-and-pm
plan: 04
subsystem: codegen
tags: [methods, inline-cache, object-lane, records, particles, node, ab-runner, asan, stress, fuzz]

requires:
  - phase: 19-speed-and-pm (19-03)
    provides: shapes, attribute site caches, the records benchmark
provides:
  - "a method cache per call site (cs_mc)"
  - "the object number lane: `for` bodies of arithmetic on object attributes, emitted twice (Emitter::ObjectLane, cs_num, cs_lane)"
  - "hpcbench particles workload (cst, js); cases lane_objects, lane_objects_more, rt_lane_objects, cls_method_sites"
  - "docs/performance/vs-node.md § After 19-04"
affects: [19 speed plans]

key-files:
  created: [tests/cases/lane_objects.*, tests/cases/lane_objects_more.*, tests/cases/rt_lane_objects.*, tests/cases/cls_method_sites.*, tools/hpcbench/particles.cst, tools/hpcbench/particles.js]
  modified: [src/codegen.cpp, runtime/cstar_rt.c, runtime/cstar_rt.h, docs/contracts/m2c-semantics.md, docs/internals/code-generation.md, docs/internals/runtime.md, docs/performance/vs-node.md, docs/performance/optimization.md, docs/development/benchmarking.md, tools/hpcbench/run.py, tools/hpcbench/README.md, CHANGELOG.md]

key-decisions:
  - "every lane check comes before the first write; a pass that fails one runs completely in the ordinary copy"
completed: 2026-12-24
---

# Phase 19 Plan 04: The records gap Summary

**`records` is 4.70× faster and now ahead of Node.js: 1.29× on the kernel (was 0.29×), 1.50× as a whole process (was 0.54×). `particles`, with float attributes, is 5.80× faster: 0.90× kernel, 1.24× whole process. No benchmark's or test case's output changed.**

## Acceptance Criteria Results

| Criterion | Status | Evidence |
|---|---|---|
| AC-1 method site caches | Pass | cls_method_sites; every positional literal method call has a site |
| AC-2 the lane | Pass | lane_objects, lane_objects_more, rt_lane_objects |
| AC-3 no visible difference | Pass | A vs B: 514 cases, 0 differ (rt_tcp_refused varies under either driver); all 29 benchmark programs identical. 541/0 tests, smoke 1775/1775, docs 72 samples and 404 links, 0 warnings (make, windows, sdk). Random-loop fuzzer: 0 differences in 12 programs after the NaN fix below |
| AC-4 memory safety | Pass | ASan: no report; gc_shapes needs quarantine_size_mb=0. 64 KiB: 0 differences. Every safe point: the three documented `collect()` lines; TIMEOUT gc_shapes. The full stress runs predate the NaN fix; 15 object cases were rerun on the committed code under both, 0 differences. Four planted bugs caught: no n_slots check (lane_objects_more), check after the first write (lane_objects), aliases ignored (lane_objects_more), class ignored (cls_method_sites, lane_objects_more) |
| AC-5 speed | Pass | table below |
| AC-6 recorded | Pass | contract m2c §1.4 amendment, code-generation.md, runtime.md, optimization.md, vs-node.md (additions only), CHANGELOG |

| AC-5 target | Result |
|---|---|
| records ≥ 1.0× Node.js, kernel and wall | 1.29× / 1.50× |
| records kernel ≥ 3× A | 4.70× |
| particles kernel ≥ 2× A | 5.80× |
| nothing > 5% slower | list_ops, text_ops, while_int, cross_scope looked 6–29% slower over 5 rounds; over 15 rounds 1.05× / 0.99× / 1.09× / 0.97×, aligned builds 0.95× / 0.96× / 1.04× / 1.05× (list_ops aligned: 0.9 ms by minimum, 3% faster by median: read as noise) |
| peak RSS ≤ 1.10× A | ≤ 1.01× |
| server ≥ 0.9× A | 0.93× / 0.95× / 1.02× |
| build time ≤ 1.10× A | records 1.085×, particles 1.095× (15 rounds): close to the limit |

## Task Commits

1. Cases and the particles benchmark — `a193194`
2. Method site caches (with the contract amendment) — `ce22918`; the object number lane — `e1498da`
3. Results and docs — `c0d65f3`

## Deviations from Plan

1. **A fourth case, lane_objects_more:** the first set missed paths of the lane, and no case caught the planted "no n_slots check" bug.
2. **A fuzzer** (random loop bodies, old against new driver; scratch only, not in the repository) found that two NaN operands could print `nan` instead of `-nan`. Fixed by keeping the operand order of additions and products. The old compiler itself varied this sign between places in the code, so it cannot be promised everywhere.
3. **Benchmarks were timed by a scratch script over kept binaries** instead of `tools/ab/run.py --bench`, so that build times and run times came from one build. Same method: interleaved, pinned, minimum.

## Deferred / open

- Windows run: waits on a push, with 16–19-03.
- The lane does not take `if`, `while`, `/`, comparisons, float `%`, methods whose name two classes define, or top-level loops. `if` and `/` matter most. More forms cost build time, and two programs are already near the 10% limit.
- Still behind Node.js on the kernel: ptrlist 0.85×, particles 0.90×, wordfreq 0.91×.
- The process manager is still to be planned.
