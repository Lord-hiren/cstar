# hpcbench — the scoreboard for the speed phases

A small, honest A/B corpus for measuring the five speed dimensions against
optimized C, plus the categories where C should win outright (branchy
logic, pointer chasing, I/O) so the scoreboard stays honest. It exists to
answer one question per workload: *does the fused cstar program match
hand-written single-pass C, and by how much does it beat the unfused
forms?* Since Phase 19 the object and text workloads also run in Node.js
(`js` variants), the rival named in the project's speed goal.

## Workloads

| Workload | Kernel | Variants |
|---|---|---|
| `saxpy` | `y = 2.5 * x + y`, 40 passes over 8M doubles | `pen-fused`, `c-multi`, `c-fused` |
| `chain3` | `z = (2.0 * x + 1.0) * 3.0 + 0.5`, 30 passes | `pen-fused`, `pen-dyn`, `c-multi`, `c-fused` |
| `dot` | `s = dot(x, y)`, 50 passes over 8M doubles | `pen-fused`, `c-fused` |
| `collatz` | total stopping steps over 1M..4M — unpredictable branches | `pen`, `c` |
| `ptrlist` | 6 passes over a shuffled 1M-node linked list — dependent loads | `pen`, `c`, `js` |
| `records` | 20 passes over 200k objects with five attributes: four reads, one update and one method call each | `pen`, `js` |
| `particles` | 20 passes over 200k objects with float attributes: a method that updates three of them, then an energy sum over all five | `pen`, `js` |
| `io` | write 600k formatted records, read the file back, 4 reps | `pen`, `pen-join`, `c-stdio`, `c-raw` |
| `wordfreq` | split a ~5 MB text into lines and 700k words, lower-case them, count them in a map, rank by count; 5 timed runs | `pen`, `js` |

8M doubles = 64 MB per array — comfortably past any LLC, so every pass
pays real DRAM bandwidth and *pass count is the structural term*.

**The baselines, defined honestly:**

* **c-multi** — one C loop per operation, with real temporary arrays.
  This is what an unfused compilation emits and a common clarity-first C
  style. It is a legitimate C program, compiled with the same flags.
* **c-fused** — one C loop holding the whole expression: what a C
  programmer writes by hand for these kernels, and what `clang -O3`
  vectorizes to. This is the bar for *parity*.
* **pen-dyn** (`chain3` only) — the same cstar arithmetic with a
  float-variable coefficient, which the v1 shape lattice deliberately
  does not prove (scalars must be int-lane or literals), so the statement
  takes the dynamic route: one heap temporary per operator. Same
  checksum, identical math — it prices **fusion itself**.
* **collatz / ptrlist** — one idiomatic form per language, no fusion
  analogue: collatz is all dependency chain and unpredictable branches
  (cstar's proven-int slots compile to raw int64 C), ptrlist is the
  object model under a latency-bound dependent load chain (class
  instances chasing `val`/`nxt` attributes, identical Lehmer-LCG shuffled
  chain in both languages).
* **records** — everyday object code, where ptrlist is the cache-miss
  case: the five attributes are set in the constructor, the objects are
  visited in creation order, and every visit reads attributes past the
  second one, writes one and calls a method.
* **particles** — the same kind of code with floats: a method moves each
  object (it writes two float attributes and a counter) and the loop adds
  up an energy, so products and sums of floats and one integer meet in
  one expression. The checksum is the sum scaled and cut to an integer.
* **io** — the same task, idiomatic in each language: `pen` writes one
  formatted record per `f.write` call, `c-stdio` one `fprintf` per
  record; `pen-join` preformats+joins into one `write`, `c-raw`
  preformats into one `fwrite` (each language's fused-write form). The
  runner deletes the data file the workloads leave in the temp dir
  (cstar has no file-delete builtin).
* **wordfreq** — text and map work: a Lehmer LCG builds the same
  ~5 MB text in both languages (words from a 2 000-word vocabulary,
  skewed toward the first words, in lower, Title or UPPER case), and the
  timed section splits it on newlines and spaces, lower-cases every word,
  counts the words in a map and ranks them by count, ties by word. The
  checksum covers the top 100 (rank, count and a hash of each word), so
  a different count or order fails the run. One untimed warm-up run
  comes first, as elsewhere.
* **js** — the same program in plain idiomatic JavaScript, run with
  `node <file>.js` and no flags: `ptrlist.js` gives its class a
  constructor that sets both fields (one fixed object shape, the case
  V8 handles best); `wordfreq.js` counts in a `Map` and ranks with one
  `Array.prototype.sort` and a two-key comparator, where `wordfreq.cst`
  uses two stable `sorted` passes (by word, then by count). The kernel
  is timed with `process.hrtime.bigint()`, the same monotonic clock.
  When `node` is not on `PATH` the runner prints a note and skips the
  `js` variants.

All three `.cst` files exercise the fused kernel emitter
(`analyze_native_fvecs`); all C files compile with the driver's own line:
`-std=c11 -O3 -march=native`, and never `-ffast-math` (bit parity is a
contract).

## Method (the repo's rules, applied)

* **Primary metric: kernel seconds**, measured inside each program with
  the same clock (`CLOCK_MONOTONIC` in C, `clock()` in cstar) around
  the timed section only — setup, checksum and printing are outside.
* **One warm-up pass before the timed section, in every variant.** A
  fresh 64 MB buffer's first touch costs a page-fault + zero-fill pass
  (measured: ~140 ms on this host) that has nothing to do with kernel
  speed; C pays it in its setup fill, so the `.cst` variants pay it in an
  explicit untimed statement (which also parks the buffer in the
  runtime's reuse pool). The warm-up is value-neutral, or applied
  symmetrically when it is not (saxpy gets 41 passes in every variant).
* **Secondary: whole-process CPU time** (user + system), read with
  `wait4` for each run's own process (single-threaded work, so it
  corroborates rather than replaces the kernel clock; Node.js also runs
  helper threads, so its CPU time can exceed its wall time).
* **Whole-process wall time and peak RSS** (`wait4`'s `ru_maxrss`) show
  what the kernel clock leaves out: process startup, building the data
  (ptrlist's 1M objects, wordfreq's text) and memory.
* **Interleaved, rotated, min-of-N.** The runner executes rounds in
  rotating start order (defeats thermal/scheduler drift) and reports the
  minimum of `HPCBENCH_ROUNDS` samples (default 5).
* **Checksums asserted identical** across every variant of a workload in
  every round (exact float equality — the values are exact dyadic
  doubles, so any semantic divergence fails the run).
* This host's noise floor is ±30–50%: **only effects ≥ ~1.5× should be
  claimed** from these numbers.

## Running

```bash
make                                   # build/cstar must exist
python3 tools/hpcbench/run.py          # builds, verifies, runs, prints the tables
HPCBENCH_ROUNDS=9 python3 tools/hpcbench/run.py   # more samples
```

`--write` also saves the tables to `RESULTS.md`, replacing the run
recorded there; keep that file as it is unless you mean to re-record.

Build artifacts go to a temporary directory — nothing is left in the
tree. Exit code 1 means a build failure, a crash, or a checksum
mismatch (i.e. the comparison itself is invalid — never report those
numbers).

## Reading the results

* `pen-fused` ≈ `c-fused` (within noise) is **parity with hand-written
  SIMD C** — the Phase 1 bar.
* `pen-fused` vs `c-multi` is the pass-count win over idiomatic
  multi-statement C (chain3: one pass instead of three → the big number
  available without leaving a single core).
* `pen-fused` vs `pen-dyn` is the fusion win *inside* cstar.
* Beating `c-fused` itself is what the later phases are for (multicore
  over race-free loops, layout, work elimination) — do not expect it here.
* `collatz` tests whether the int-lane keeps branchy scalar code at C
  speed; `ptrlist` prices the object model (attribute lookup under a
  dependent-load chain, where memory latency hides some but not all of
  the instruction overhead); `io` prices formatted write throughput.
  These three are where C is expected to win — the `vs fastest C`
  ratio column exists mainly for them.
* `vs js` compares kernel times after one warm-up run, so Node.js's JIT
  has compiled the hot loop; `vs js (wall)` compares whole processes,
  startup and data building included. Above 1× means cstar is faster.

Recorded runs live in [RESULTS.md](RESULTS.md) (2026-10-18, before the
`js` variants). The comparison with Node.js recorded for Phase 19 is in
[vs-node.md](../../docs/performance/vs-node.md).
