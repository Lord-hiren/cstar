# cstar against Node.js

The speed goal for Phase 19 is to **match or beat Node.js**. This page
records where cstar stood on 2026-12-22, before any Phase 19 speed work:
the HTTP server, an object-heavy program and a text-heavy program, measured
on one machine. Later plans compare their results with these numbers. To
measure again, run the two commands below on the same machine and compare
medians, never single runs.

## The machine and the method

* **Machine:** AMD EPYC 9354P, a KVM virtual machine with 2 vCPUs (one
  thread per core), Linux 6.8.0-147, Ubuntu clang 18.1.3.
* **Versions:** cstar 0.4.0 (the Phase 19 branch, before any speed
  change); Node.js v24.24.0 with default flags.
* **HTTP server:** `bash bench/run-server.sh 5`. It compares cstar's
  `http_app` with Node.js's built-in `http` module. Each server runs pinned
  to CPU 0 and the load generator (`bench/tools/httpload.c`) to CPU 1.
  Every run uses 50 keep-alive connections with one request in flight each,
  10 000 warm-up requests, then 200 000 timed requests, and every reply is
  checked byte for byte. There are 5 rounds; each starts both servers
  fresh, with the order rotating. The method is described in
  [benchmarking](../development/benchmarking.md#against-nodejs-the-http-server).
* **Programs:** `python3 tools/hpcbench/run.py`. It runs 5 interleaved
  rounds and reports the minimum of each value. Each variant must print the
  same checksum in every round. The kernel time is the program's own clock
  around the timed section, after one untimed warm-up run (so Node.js's
  JIT has compiled the hot loop). The wall time, CPU time and peak RSS
  cover the whole process. The method is in the
  [hpcbench README](../../tools/hpcbench/README.md).

## The HTTP server

The three scenarios are `GET /plain` (13 bytes of text), `GET /json` (a
small map as JSON) and `POST /echo/7` (parse a 50-byte JSON body, then
reply with it inside a map). The server code is in `bench/server/hello.cst`
and `bench/server/hello.js`.

| Scenario | Server | Best req/s | Median req/s | Median p99 ms | Server CPU % |
|---|---|---:|---:|---:|---:|
| `plain` | cstar | 58614 | 51665 | 3.02 | 97 |
| `plain` | Node.js | 37938 | 33583 | 4.36 | 95 |
| `json` | cstar | 53894 | 49426 | 3.23 | 95 |
| `json` | Node.js | 35951 | 31642 | 4.40 | 96 |
| `echo` | cstar | 44620 | 42699 | 3.45 | 97 |
| `echo` | Node.js | 24855 | 22463 | 5.26 | 99 |

| Scenario | cstar / Node.js (median req/s) |
|---|---:|
| `plain` | 1.54× |
| `json` | 1.56× |
| `echo` | 1.90× |

The peak memory of the server process was 11.9 MB for cstar and 87.7 MB
for Node.js.

* **cstar was faster in every run.** Its slowest run beat Node.js's
  fastest in all three scenarios. Single runs varied by up to 20% from
  the median on this 2-vCPU virtual machine (cstar `json`: 39851 to
  53894 req/s), which is why the tables compare medians over 5 rounds.
* **Both servers kept their core busy** (95–99% CPU), so these are the
  servers' own limits on one core, not the load generator's.
* **The replies are not byte-identical.** Node.js sends three headers
  that cstar does not: `Date`, `Connection: keep-alive` and
  `Keep-Alive: timeout=5`, about 84 more bytes per reply (cstar's replies
  have no `Date` header, SPEC §5.11.14). cstar's JSON has a space after
  each `,` and `:` (`json_text`, as in Python), so its `json` and `echo`
  bodies are 3 and 10 bytes longer. The runner checks each server's exact
  bytes, and checks that both JSON bodies decode to the same value.

## Programs: objects and text

| Workload | Variant | Kernel s | CPU s | Wall s | Peak RSS MB |
|---|---|---:|---:|---:|---:|
| `ptrlist` | cstar | 1.296 | 2.500 | 2.504 | 366.5 |
| `ptrlist` | C | 0.859 | 0.953 | 0.954 | 47.8 |
| `ptrlist` | Node.js | 0.947 | 1.612 | 1.557 | 178.9 |
| `wordfreq` | cstar | 3.110 | 3.817 | 3.819 | 82.8 |
| `wordfreq` | Node.js | 0.599 | 1.011 | 0.974 | 148.5 |

| Workload | cstar vs Node.js, kernel | cstar vs Node.js, whole process (wall) |
|---|---:|---:|
| `ptrlist` | 0.73× | 0.62× |
| `wordfreq` | 0.19× | 0.26× |

Each ratio is Node.js's time divided by cstar's, so above 1× means cstar
is faster.

* **`ptrlist`** builds a linked list of 1 million class instances,
  chained in a shuffled order, and walks it 6 times. The walk is the
  kernel, and building the list is setup. In the kernel cstar is 1.37×
  slower than Node.js (and 1.51× slower than C). Everything outside the
  kernel (starting the process, building the list, the warm-up walk)
  takes cstar 1.21 s against Node.js's 0.61 s, and cstar's peak memory
  is twice Node.js's.
* **`wordfreq`** splits a 5 MB text into 700 000 words, lower-cases them,
  counts them in a map and ranks them by count, 5 times over. cstar takes
  0.89 µs per word against Node.js's 0.17 µs, which makes it 5.2× slower.
  It uses less memory than Node.js: 83 MB against 149 MB.

## The biggest gaps

Every comparison on this page, ranked from cstar's worst ratio to its
best (above 1× means cstar is faster):

| Rank | Comparison | cstar vs Node.js |
|---:|---|---:|
| 1 | `wordfreq`, kernel | 0.19× |
| 2 | `wordfreq`, whole process | 0.26× |
| 3 | `ptrlist`, whole process | 0.62× |
| 4 | `ptrlist`, kernel | 0.73× |
| 5 | HTTP `plain` | 1.54× |
| 6 | HTTP `json` | 1.56× |
| 7 | HTTP `echo` | 1.90× |

On memory, cstar uses less than Node.js for `wordfreq` (83 MB against
149 MB) and for the server (12 MB against 88 MB), but twice as much for
`ptrlist` (366 MB against 179 MB).

Where the time goes in the four comparisons cstar loses, measured with
`perf record` on the cstar binaries:

1. **`wordfreq`: allocation and the collector.** Each run makes about 1.46
   million short texts. `split` copies every line and every word into a
   text of its own, and `lower()` returns a new text even when the word is
   already in lower case. Each text is a separate `malloc`. The profile
   (time spent in each function itself, over the whole run) splits as
   follows:

   | Where | Share of the time |
   |---|---:|
   | libc: `malloc`, `free` and `realloc`, called by the allocator and by the collector's sweep | 32% |
   | full collections, marking and sweeping (`cs_gc_collect_full`) | 17% |
   | the counting loop itself (`count_words`) | 15% |
   | entering each new text into the collector's set of text blocks (`cs_gc_tset_insert`) | 10% |
   | allocating GC blocks (`cs_gc_new_full`) | 8% |
   | method calls on values whose type is unknown at compile time (`cs_call_method`: `line.split`, `w.lower`, `counts.get`) | 8% |
   | everything else (`split`'s scan, iteration, map stores, …) | 10% |

   The collector has no generations, so every collection marks every live
   object again, including the 58 000 lines kept from building the text
   and the 58 000 that `split` makes.
2. **`ptrlist`: the size of an instance.** A cstar instance is one GC
   block with a 256-byte payload: a 128-byte object header, then its first
   two attributes as 64-byte (name, value) entries. C's node is 16 bytes.
   Each step of the walk therefore reads three cache lines and checks the
   attribute names before it reads a value. The walk and the setup loops
   are compiled into `main` (75% of the profile). With a block header of
   32 bytes, the million instances take about 300 MB of the 366 MB. A run
   with `clock()` calls between the steps split the time outside the
   kernel as follows: building the instances 0.48 s, building and
   shuffling the order list 0.18 s, linking the nodes 0.18 s and the
   warm-up walk 0.19 s.

## After 19-02 (2026-12-23): small-block pages

The first speed change of Phase 19 took on the largest gap above, the cost
of allocation in `wordfreq`. Blocks of at most 512 bytes now come from
64 KiB pages instead of one `malloc` each, and the collector recognises heap
text by its page instead of a set that every new text entered
([runtime internals](../internals/runtime.md)). The machine, the versions of
Node.js and clang, and the method are those above. What a program prints and
when the collector runs did not change.

### Programs

| Workload | Variant | Kernel s | CPU s | Wall s | Peak RSS MB |
|---|---|---:|---:|---:|---:|
| `ptrlist` | cstar | 1.207 | 2.234 | 2.235 | 352.0 |
| `ptrlist` | C | 0.852 | 0.937 | 0.938 | 47.9 |
| `ptrlist` | Node.js | 0.929 | 1.569 | 1.502 | 179.9 |
| `wordfreq` | cstar | 0.601 | 0.841 | 0.842 | 65.0 |
| `wordfreq` | Node.js | 0.542 | 0.923 | 0.897 | 147.8 |

| Workload | cstar vs Node.js, kernel | cstar vs Node.js, whole process (wall) |
|---|---:|---:|
| `ptrlist` | 0.77× (was 0.73×) | 0.67× (was 0.62×) |
| `wordfreq` | 0.90× (was 0.19×) | 1.07× (was 0.26×) |

`wordfreq` now finishes before Node.js as a whole process, in less than half
the memory; its kernel is still 11% slower. `ptrlist` hardly moved: its
problem is the size of an instance, which this change does not touch.

### The HTTP server

| Scenario | Server | Best req/s | Median req/s | Median p99 ms | Server CPU % |
|---|---|---:|---:|---:|---:|
| `plain` | cstar | 65738 | 57865 | 2.76 | 94 |
| `plain` | Node.js | 41765 | 40226 | 2.86 | 98 |
| `json` | cstar | 65214 | 62417 | 2.25 | 97 |
| `json` | Node.js | 40049 | 38053 | 2.94 | 99 |
| `echo` | cstar | 55384 | 51536 | 2.73 | 96 |
| `echo` | Node.js | 27378 | 25980 | 4.25 | 99 |

| Scenario | cstar / Node.js (median req/s) | New / old cstar (median req/s) |
|---|---:|---:|
| `plain` | 1.44× | 1.07× |
| `json` | 1.64× | 1.19× |
| `echo` | 1.98× | 1.10× |

The peak memory of the server process was 11.4 MB for cstar and 86.8 MB for
Node.js. The last column compares with the old runtime measured the same
evening (53927, 52539 and 46724 req/s), not with the baseline above: the
machine was faster that day for Node.js too. Two of the 15 cstar runs fell to
about half speed (`plain` 27486, `echo` 28644 req/s), which medians absorb.

### Old and new runtime

`tools/ab/run.py --bench`, 5 rounds, minimum of each value. The programs that
moved by more than 5%:

| Program | Old | New | Speed-up | Peak RSS MB, old → new |
|---|---:|---:|---:|---:|
| `wordfreq`, kernel | 2.992 s | 0.631 s | 4.74× | 82.7 → 65.0 |
| `io_join`, kernel | 0.917 s | 0.428 s | 2.14× | 322.5 → 250.6 |
| `m2b/dispatch_ops`, wall | 0.132 s | 0.113 s | 1.17× | 15.1 → 15.1 |
| `m2b/text_ops`, wall | 0.120 s | 0.109 s | 1.10× | 15.1 → 15.1 |
| `m2b/while_string`, wall | 0.030 s | 0.028 s | 1.10× | 15.1 → 15.1 |
| `chain3_dyn`, kernel | 0.951 s | 0.870 s | 1.09× | 840.4 → 840.4 |

No program is slower because of the change. `collatz`, which allocates
nothing, took 8% longer in ordinary builds (15 rounds, kernel 0.509 s against
0.555 s) and the same time once both runtimes and programs were built with
`-falign-functions=64` (0.502 s against 0.499 s): the new runtime only moved
its loop to a less lucky address
([optimization §9](optimization.md)). Programs that finish in under 10 ms
varied by up to 12% either way over 5 rounds; over 600 runs, the smallest
program takes the same time under both (median 9.0 and 9.1 ms).

### Where `wordfreq` spends its time now

| Where | Share of the time |
|---|---:|
| the collector: marking and sweeping (`cs_gc_collect_full`, `cs_gc_mark_value`) | 14% |
| method calls on values whose type is unknown at compile time (`cs_call_method`) | 12% |
| the counting loop itself (`count_words`) | 11% |
| the Linux kernel, mostly giving the process memory | 10% |
| libc, all of it (`malloc`, `free`, `memcpy`, …) | 10% |
| allocating GC blocks (`cs_gc_new_full`) | 8% |
| hashing map keys (`cs_hash_value`) | 8% |
| everything else (`split`, map stores, iteration, `lower`, …) | 27% |

`malloc`, `free` and the text set were 42% of a run more than four times as long. The
next targets are method dispatch for `wordfreq` and the instance layout for
`ptrlist`.

## After 19-03 (2026-12-23): smaller instances

The second speed change took on the size of an instance. An instance now
keeps only its attribute values; the names are in a *shape* that all
instances with the same attributes in the same order share, and every
attribute site in the generated code remembers the last shape it saw
([runtime internals](../internals/runtime.md#instances-and-shapes)). An
instance with two attributes takes 128 bytes instead of 288, block header
included. The machine, the versions of Node.js and clang, and the method are
those above. No program's output changed.

`records` is a new workload, so that the change is not judged by `ptrlist`
alone: 200 000 objects with five attributes, visited in creation order in 20
passes, each visit reading four attributes, updating one and calling a small
method.

### Programs

| Workload | Variant | Kernel s | CPU s | Wall s | Peak RSS MB |
|---|---|---:|---:|---:|---:|
| `ptrlist` | cstar | 1.189 | 1.919 | 1.920 | 195.9 |
| `ptrlist` | C | 0.855 | 0.931 | 0.933 | 47.9 |
| `ptrlist` | Node.js | 0.893 | 1.533 | 1.447 | 179.0 |
| `records` | cstar | 0.346 | 0.452 | 0.454 | 58.4 |
| `records` | Node.js | 0.102 | 0.278 | 0.246 | 146.4 |
| `wordfreq` | cstar | 0.603 | 0.844 | 0.845 | 66.0 |
| `wordfreq` | Node.js | 0.547 | 0.944 | 0.905 | 148.9 |

| Workload | cstar vs Node.js, kernel | cstar vs Node.js, whole process (wall) |
|---|---:|---:|
| `ptrlist` | 0.75× (19-02: 0.77×) | 0.75× (19-02: 0.67×) |
| `records` | 0.29× | 0.54× |
| `wordfreq` | 0.91× (19-02: 0.90×) | 1.07× (19-02: 1.07×) |

**`ptrlist` did not close on Node.js in the kernel.** Measured side by side,
the new runtime walks the list 1.23× faster than the old one (next table).
But the kernel times of the two sessions cannot be compared: the old runtime
took 1.207 s in the 19-02 session and 1.411 s in this one. The walk
waits for memory, whose speed on this shared virtual machine changes from
hour to hour. The whole process did gain, and its memory is now close to
Node.js's (196 MB against 179 MB). `records` is the largest gap on this page
now, even after becoming 4× faster.

### Old and new runtime

`tools/ab/run.py --bench`, 5 rounds, minimum of each value. The two programs
that use instances:

| Program | Old | New | Speed-up | Peak RSS MB, old → new |
|---|---:|---:|---:|---:|
| `records`, kernel | 1.452 s | 0.359 s | 4.04× | 226.0 → 58.6 |
| `records`, wall | 1.861 s | 0.481 s | 3.87× | |
| `ptrlist`, kernel | 1.411 s | 1.145 s | 1.23× | 352.0 → 195.9 |
| `ptrlist`, wall | 2.431 s | 1.894 s | 1.28× | |

The other 26 programs have no classes. Those that take longer than 10 ms
moved between 0.93× and 1.07×, and no program's peak memory grew by more than
2%. Three of them looked 5–7% slower and were
measured again over 15 rounds, with ordinary builds and with both runtimes
and programs built with `-falign-functions=64`
([optimization §9](optimization.md)). All three are within 5%:

| Program, wall | Old | New | Speed-up | Speed-up, aligned builds |
|---|---:|---:|---:|---:|
| `m2b/coll_mixed` | 0.0723 s | 0.0720 s | 1.00× | 1.02× |
| `mixed` | 0.0272 s | 0.0284 s | 0.96× | 0.98× |
| `float_loop` | 0.5714 s | 0.5970 s | 0.96× | 0.98× |

### The HTTP server

| Scenario | Server | Best req/s | Median req/s | Median p99 ms | Server CPU % |
|---|---|---:|---:|---:|---:|
| `plain` | cstar | 73597 | 65293 | 2.28 | 96 |
| `plain` | Node.js | 41522 | 39087 | 3.11 | 98 |
| `json` | cstar | 67221 | 66488 | 2.24 | 96 |
| `json` | Node.js | 40873 | 37584 | 3.14 | 98 |
| `echo` | cstar | 58447 | 54420 | 2.36 | 97 |
| `echo` | Node.js | 29007 | 27716 | 3.92 | 99 |

| Scenario | cstar / Node.js (median req/s) | New / old cstar (median req/s) |
|---|---:|---:|
| `plain` | 1.67× | 1.05× |
| `json` | 1.77× | 1.13× |
| `echo` | 1.96× | 0.98× |

The old runtime, measured right after, reached 61969, 59070 and 55493 req/s.
The server's peak memory was 11.6 MB for cstar and 87.5 MB for Node.js. The
server creates no instances, so these differences show the noise between
two sessions of 5 rounds rather than a gain.

### Where `ptrlist` spends its time now

`perf record` over the whole run puts 84% of the time in `main`, which holds
the walk and the setup loops. Storing into the order list (`cs_index_set`)
takes 4%, the collector's marking and sweeping under 2%, and nothing else
more than 1%. A step of the walk now reads two cache lines instead of three.
C's node fits in one. A model of the walk in C, made while planning this
change, took 0.911 s with 128-byte nodes and 0.864 s with 64-byte nodes, so
a still smaller instance would gain about 5% more.

## After 19-04 (2026-12-24): arithmetic on objects

The third speed change took on `records`, the largest gap of the last section.
Every `obj.m(…)` in the generated code now remembers the last class it saw and
the method it called, and a `for` loop that only does arithmetic on object
attributes is compiled twice: a fast copy that checks its objects once per pass
and then runs as plain machine arithmetic, and the ordinary copy for every pass
that does not fit
([code generation](../internals/code-generation.md#the-object-number-lane)).
The machine, the versions of Node.js and clang, and the method are those above.
No program's output changed.

`particles` is a new workload, so that the change is not judged by `records`
alone: 200 000 objects with float attributes, visited in 20 passes. Each visit
calls a method that writes three attributes, then adds an energy term to a sum.

### Programs

| Workload | Variant | Kernel s | CPU s | Wall s | Peak RSS MB |
|---|---|---:|---:|---:|---:|
| `records` | cstar | 0.081 | 0.178 | 0.180 | 58.6 |
| `records` | Node.js | 0.105 | 0.314 | 0.269 | 146.3 |
| `particles` | cstar | 0.122 | 0.227 | 0.227 | 58.6 |
| `particles` | Node.js | 0.110 | 0.316 | 0.281 | 148.9 |
| `ptrlist` | cstar | 1.145 | 1.983 | 1.985 | 196.0 |
| `ptrlist` | C | 0.910 | 0.998 | 1.005 | 47.9 |
| `ptrlist` | Node.js | 0.979 | 1.631 | 1.557 | 179.8 |
| `wordfreq` | cstar | 0.662 | 0.955 | 0.957 | 66.0 |
| `wordfreq` | Node.js | 0.603 | 1.041 | 1.005 | 148.5 |

| Workload | cstar vs Node.js, kernel | cstar vs Node.js, whole process (wall) |
|---|---:|---:|
| `records` | 1.29× (19-03: 0.29×) | 1.50× (19-03: 0.54×) |
| `particles` | 0.90× | 1.24× |
| `ptrlist` | 0.85× (19-03: 0.75×) | 0.78× (19-03: 0.75×) |
| `wordfreq` | 0.91× (19-03: 0.91×) | 1.05× (19-03: 1.07×) |

`records` is ahead of Node.js now. Still behind it are the kernels of
`ptrlist`, `particles` and `wordfreq`, and the whole process of `ptrlist`.
This change does not touch `ptrlist` or `wordfreq`: the first waits for memory,
the second calls methods of texts and maps, not of objects. Their moves since
19-03 are differences between sessions (next table).

### Old and new compiler

5 interleaved rounds, minimum of each value. The programs that use objects:

| Program | Old | New | Speed-up | Peak RSS MB, old → new |
|---|---:|---:|---:|---:|
| `records`, kernel | 0.379 s | 0.081 s | 4.70× | 58.6 → 58.6 |
| `records`, wall | 0.508 s | 0.187 s | 2.71× | |
| `particles`, kernel | 0.709 s | 0.122 s | 5.80× | 58.6 → 58.5 |
| `particles`, wall | 0.847 s | 0.224 s | 3.78× | |
| `ptrlist`, kernel | 1.121 s | 1.122 s | 1.00× | 195.9 → 196.0 |
| `ptrlist`, wall | 1.924 s | 1.896 s | 1.02× | |

The other 26 programs have no classes. Those that take longer than 10 ms moved
between 0.91× and 1.05×, and no program's peak memory grew by more than 2%.
The four that looked more than 5% slower were measured again over 15 rounds,
with ordinary builds and with both compilers' programs and runtimes built with
`-falign-functions=64` ([optimization §9](optimization.md)):

| Program, wall | Old | New | Speed-up | Speed-up, aligned builds |
|---|---:|---:|---:|---:|
| `m2b/list_ops` | 0.0187 s | 0.0178 s | 1.05× | 0.95× |
| `m2b/text_ops` | 0.0903 s | 0.0916 s | 0.99× | 0.96× |
| `m2b/while_int` | 0.0077 s | 0.0071 s | 1.09× | 1.04× |
| `varq/cross_scope` | 0.0100 s | 0.0103 s | 0.97× | 1.05× |

With ordinary builds none is more than 3% slower. The aligned `list_ops` is the
lowest value, 0.9 ms slower by its minimum and 3% faster by its median: noise
at this length.

### Build times

The loop is in the program twice, so clang has more to compile. Minimum of 15
interleaved `cstar build` runs:

| Program | Old | New | New / old |
|---|---:|---:|---:|
| `records` | 0.328 s | 0.356 s | 1.09× |
| `particles` | 0.398 s | 0.436 s | 1.10× |
| `wordfreq` (no such loop) | 0.392 s | 0.389 s | 0.99× |

The large generated programs in `bench/cases`, which take clang up to five
minutes, built in 0.98× to 1.02× of the old time (one build each).

### The HTTP server

| Scenario | Server | Best req/s | Median req/s | Median p99 ms | Server CPU % |
|---|---|---:|---:|---:|---:|
| `plain` | cstar | 57902 | 55372 | 2.77 | 94 |
| `plain` | Node.js | 35748 | 26503 | 8.45 | 85 |
| `json` | cstar | 62476 | 54888 | 2.78 | 95 |
| `json` | Node.js | 33957 | 32496 | 4.14 | 97 |
| `echo` | cstar | 48333 | 48074 | 2.84 | 96 |
| `echo` | Node.js | 23916 | 22614 | 5.58 | 98 |

| Scenario | cstar / Node.js (median req/s) | New / old cstar (median req/s) |
|---|---:|---:|
| `plain` | 2.09× | 0.93× |
| `json` | 1.69× | 0.95× |
| `echo` | 2.13× | 1.02× |

The old compiler's server, measured right after, reached 59478, 57525 and 47125
req/s. Its peak memory was 11.7 MB, the new one's 11.5 MB and Node.js's
86.8 MB. The server's program has no classes, so the last column shows the
noise between two sessions. Both servers were slower than in the 19-03
session, Node.js by more: compare only within a session.

### What the fast copy does not take

The loop must be in a function and its body a straight line of assignments and
method calls. These common forms get the ordinary copy only, with the method
caches: an `if` in the body, a `while` loop, `/` and comparisons, `%` of a
float, a method whose name two classes define, and a loop at the top level of
the program. `if` and `/` are the likeliest to matter in real programs.

## Measuring again

```bash
make                                   # build/cstar
bash bench/run-server.sh 5             # the HTTP server tables (needs node and python3)
python3 tools/hpcbench/run.py          # the program tables (node optional: without it the js variants are skipped)
```

Neither command writes a results file. To record a new baseline, add a
dated section to this page; do not edit the numbers above.
