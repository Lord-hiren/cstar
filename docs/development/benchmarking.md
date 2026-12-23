# Benchmarking

The harness in `bench/` measures compiled cstar programs against hand-written
C++ twins that do exactly the same work and print byte-identical output. Results
and interpretation live in [performance](../performance/README.md); this page is
how to run it.

## Prerequisites

`clang` and `clang++`, `python3` (case generators only), `bash`, GNU coreutils,
and ideally `taskset` (runs are pinned to core 0 when it is available, and fall
back to unpinned otherwise). Build the toolchain first (`make`).

## The runners

| Script | Compiler under test | Cases | Writes |
|---|---|---|---|
| `bench/run.sh` | the **preserved M1 compiler** `bench/tools/pentest-m1` (never invokes `make`, never touches `build/cstar`); it only accepts `.pen`, so it builds byte-identical copies in `bench/bin/m1src/` | `bench/cases/*.cst` — M1 call-chain workloads | `bench/results/m1-baseline.md`, `timings.txt`, `rss.txt`, `compile-*.txt` |
| `bench/run-m2b.sh` | current `build/cstar` | `bench/cases/m2b/` — real loops, collections, closures | `m2b-baseline.md`, `*-m2b.txt` |
| `bench/run-m2c.sh` | current `build/cstar` | the same `m2b/` cases | `m2c-baseline.md`, `*-m2c.txt` (including before/after tables vs the recorded 2B run) |
| `bench/run-varq.sh` | current `build/cstar` | `bench/cases/varq/cross_scope.{cst,cpp}` | `varq-baseline.md` |
| `bench/run-server.sh` | current `build/cstar` against Node.js (`node` on `PATH`) | `bench/server/hello.{cst,js}`: three HTTP scenarios (below) | nothing: it prints Markdown tables |
| `tools/ab/run.py` | any two `cstar` drivers, A and B | every test case, and every program in `bench/cases/` and `tools/hpcbench/` ([below](#ab-two-drivers)) | nothing: it prints a Markdown table |

> **Warning — the runners overwrite recorded baselines.** `run-m2b.sh`,
> `run-m2c.sh` and `run-varq.sh` all measure whatever `build/cstar` currently is
> and rewrite their files in `bench/results/`. The checked-in `m2b`/`m2c` results
> are the *recorded* baselines that the docs in `docs/performance/` quote.
> Copy them elsewhere (or commit first) before re-running, and update the baseline
> documents if you intend a new recording.

Only `bench/run.sh` is insulated from the compiler you are developing, because it
uses the frozen M1 binary. Note that `bench/gen.py` writes the M1 syntax that
binary needs (`function f0(a):`), which today's cstar rejects, while the
checked-in `bench/cases/*.cst` use the current syntax: running `run.sh`
rewrites those seven files, so restore them with `git checkout bench/cases`
afterwards.

Until cstar 0.4 the cases were `.pen` files and the runners called
`build/pentest`; the recorded results in `bench/results/` keep those names and
the `pen` labels (the runners still write `pen` as the side label and
`compile-pen.txt`, so new and recorded files line up).

## What every runner does

For each case (a `<name>.cst` and a `<name>.cpp` twin):

1. regenerate the `.cst` from the generator (`bench/gen.py`, `bench/gen-m2b.py`) —
   deterministic, no randomness;
2. build the twin: `clang++ -std=c++17 -O2` into `bench/bin/`;
3. build the `.cst` with `cstar build` (`pentest-m1 build` for `run.sh`; it never serves from the program
   cache) and record the cold compile time;
4. **assert both binaries print byte-identical output** and abort loudly if not;
5. run each binary `BENCH_REPS` times (default 7; 9 for `run-varq.sh`), pinned to
   one core, timing **execution only**, and report min and median wall time plus
   peak RSS;
6. probe the `run`-mode cache (cold vs warm) on one case;
7. write the markdown results file (and the raw `timings-*.txt`, `rss-*.txt`, `compile-*-*.txt` tables).

`bench/bin/` and `bench/results/cache-probe/` are git-ignored.

## Environment variables

| Variable | Effect |
|---|---|
| `BENCH_REPS=n` | timing repetitions |
| `BENCH_REBUILD=1` | reuse existing binaries in `bench/bin` (compile times are then marked as not re-measured) |
| `CXX` | C++ compiler for the twins (`run-varq.sh`; default `clang++`) |

## Methodology notes

* **Min and median, not mean.** Run-to-run variance on the reference machine was
  up to ±9% on loop cases; the minimum is the robust statistic.
* **Identical work.** Twins replicate the runtime's float formatting and its
  wrapping integer semantics so outputs match to the byte.
* **Interleaved A/B for changes.** When evaluating an optimisation, alternate the
  old and new binaries over at least three runs and compare minima, and require
  identical stdout/stderr/exit codes first
  ([optimization §9](../performance/optimization.md)).
* **Cross-scope acceptance.** `run-varq.sh` passes if the cstar binary runs the
  workload in under 20 ms *or* is at least as fast as the C twin
  ([cross-scope access](../reference/cross-scope-access.md) §6); it exits non-zero
  only if both miss.

## A/B: two drivers

`tools/ab/run.py` checks a change to the compiler or the runtime against the
version before it. It needs two drivers: A, built from the commit the change
starts from, and B, the current `build/cstar`. Build A in a git worktree
outside the repository:

```bash
git worktree add /tmp/ab-base <base commit>
make -C /tmp/ab-base
make
python3 tools/ab/run.py --a /tmp/ab-base/build/cstar --b build/cstar
git worktree remove --force /tmp/ab-base
```

* `--cases` runs every `tests/cases` program under both drivers, the way the
  test suite runs it, and compares stdout, stderr and the exit code byte for
  byte. A case that differs is run again: if a driver disagrees with itself, the
  case is reported as `UNSTABLE` instead of `DIFF`. A run past `--timeout` is
  listed as `TIMEOUT`, never skipped silently.
* `--bench` builds every benchmark program with both drivers, compares the
  outputs, then times them: `--rounds` rounds (default 5), A and B alternating,
  pinned to CPU 0. The table shows the minimum wall and kernel times, the
  speed-up (A / B, above 1× means B is faster) and the peak RSS. Leave the
  machine idle while it runs.
* With neither option it does both. `--filter REGEX` picks programs by name.

It exits with 0 when no output differs and 1 when one does. If a program looks
slower for no reason in the change, rebuild both drivers with
`-falign-functions=64` and measure again before you believe it
([optimization §9](../performance/optimization.md)).

## Against Node.js: the HTTP server

`bash bench/run-server.sh [ROUNDS]` (default 5 rounds) compares cstar's `http_app`
([SPEC §5.11.14](../../SPEC.md)) with the `http` module built into Node.js. The two servers,
`bench/server/hello.cst` and `bench/server/hello.js`, answer the same three routes:

| Scenario | Request | Reply |
|---|---|---|
| `plain` | `GET /plain` | `Hello, World!`, `text/plain; charset=utf-8` |
| `json` | `GET /json` | `{"message": "Hello, World!", "id": 1}`, `application/json` |
| `echo` | `POST /echo/7` with a 50-byte JSON body | `{"id": 7, "got": <the body's value>}`, `application/json` |

Each server writes JSON with its own serializer, as a real program would: cstar with
`json_text` (`", "` and `": "` between items), Node.js with `JSON.stringify` (no spaces). Their
JSON bodies therefore differ by those spaces. The runner holds one value per scenario,
derives both servers' exact bytes from it, checks each server against its own bytes, and
checks that both bodies decode to the same value.

The runner (`bench/server/run.py`):

1. builds `bench/bin/hello_cstar` with `build/cstar build` and the load generator
   `bench/bin/httpload` from `bench/tools/httpload.c` (`clang -O2`);
2. starts both servers once and fetches each scenario with Python's `http.client`. It fails
   unless the status, `Content-Type` and the other headers match. `Date`, `Connection` and
   `Keep-Alive` (only Node.js sends them) and `Content-Length` are left out of the comparison;
3. runs `ROUNDS` rounds. Each round starts every server fresh, and the first server and the
   scenario order rotate from round to round. For each scenario it runs `httpload`: 50
   keep-alive connections, 10 000 warm-up requests, then 200 000 timed ones. Every reply is
   checked byte for byte, and any error fails the run;
4. pins each server to CPU 0 and `httpload` to CPU 1 with `taskset`, so each side has one
   core (Node.js's helper threads share its core). Without `taskset`, or on a single CPU, it
   runs unpinned and says so;
5. prints a Markdown table: best and median requests per second, the median p99 latency,
   and the server's CPU use during the runs. A server below about 100% was waiting on
   something else, such as the load generator or the machine. It also prints each
   server's peak RSS and the cstar/Node.js ratio of the medians.

`httpload` works on its own too. It keeps one request in flight per connection (no
pipelining), parses every reply and counts any wrong status, body or `Content-Type`, closed
connection or malformed reply as an error, which makes its exit code 1. It prints one line:
`requests=… errors=… seconds=… rps=… p50_us=… p90_us=… p99_us=… max_us=…`. Its options are
listed at the top of `bench/tools/httpload.c`. It waits with epoll on Linux and with
`WSAPoll` on Windows (`-lws2_32`).

Environment variables: `SERVER_BENCH_CONNS` (50), `SERVER_BENCH_REQUESTS` (200 000),
`SERVER_BENCH_WARMUP` (10 000). The server CPU and RSS columns read `/proc`, so the runner is
meant for Linux.

The runner never writes a results file. To record a run, copy its header lines and tables
into [vs-node.md](../performance/vs-node.md) with the date. Loopback benchmarks on a small
virtual machine vary by 10–20% from run to run, so compare medians over several rounds,
never single runs.

## Against Node.js: programs (`tools/hpcbench`)

`python3 tools/hpcbench/run.py` is the scoreboard of whole programs, described in the
[hpcbench README](../../tools/hpcbench/README.md). Besides its `pen` (cstar) and `c`
variants, it has a `js` kind: `node <file>.js` with default flags, no build step. Four
workloads have one:

* `ptrlist` (`ptrlist.js`): a linked list of 1 million class instances walked 6 times;
* `records` (`records.cst`, `records.js`): 200 000 objects with five attributes, each read,
  updated and asked for a method call in 20 passes;
* `particles` (`particles.cst`, `particles.js`): 200 000 objects with float attributes, moved
  by a method and summed in 20 passes;
* `wordfreq` (`wordfreq.cst`, `wordfreq.js`): a 5 MB text split into words, lower-cased,
  counted in a map and ranked by count.

The runner asserts that every variant of a workload prints the same checksum, in every
round. It reports each variant's kernel time (the program's own clock), whole-process CPU
and wall time and peak RSS, plus the ratios `vs js` (kernel) and `vs js (wall)`. When `node`
is not on `PATH` it prints a note and skips the `js` variants. Like `run-server.sh`, it only
prints, unless you pass `--write`, which replaces the recorded `tools/hpcbench/RESULTS.md`.
The numbers recorded for Phase 19 are in [vs-node.md](../performance/vs-node.md).

## Adding a case

Add the generator entry (or a hand-written pair) so that `<name>.cst` and
`<name>.cpp` compute the same thing from fixed constants, add its name to the runner's `CASE_ORDER` list (and the workload description
text the runner prints), run the runner once, and check that the
byte-identical assertion holds before trusting any timing.
