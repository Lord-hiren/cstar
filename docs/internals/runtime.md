# Runtime internals

`runtime/cstar_rt.{h,c}` (about 10,400 lines of C11; needs libc, libm and libcurl) is linked
into every cstar program. This page explains how it is organised and why. The
public contract is the header; the semantic contracts are SPEC §5–§9 and the
stage contracts. Anything marked *runtime-private* in the source is not part of
the contract between compiler and runtime.

## How the runtime is shipped

* `tools/embed.cpp` converts `cstar_rt.c` and `cstar_rt.h` into
  `build/runtime_embed.h`, which is compiled into `build/cstar`.
* `make` also precompiles the runtime with the exact on-demand flags
  (`clang -std=c11 -O3 -march=native -Wno-unknown-warning-option
  -Wno-invalid-feature-combination -c`, SPEC §10) and embeds that object plus the
  build host's CPU fingerprint (its cpuid feature flags). A first-ever compile
  installs and links the embedded object, so the cold run skips the ~6 s
  runtime compile; the fingerprint guard makes a binary copied to another CPU
  fall back safely.
* For each compile the driver writes both sources into a scratch directory. If
  the embedded object is unusable (CPU mismatch, old build), the runtime is
  built **once per distinct content, flags and CPU** into
  `$XDG_CACHE_HOME/cstar/rt-<sha>.o`; later programs only compile their own
  `gen.c` and link against that object ([CLI reference](../guide/cli.md#the-run-cache)).
  Changing any byte of the runtime (even a comment) changes the key, so the first
  run after editing it recompiles the runtime.
* The runtime needs only **libc, libm and libcurl** (libcurl backs the HTTP
  builtins) — no pthread, no other libraries. Its few operating-system calls go
  through `cs_os_*` functions: the POSIX versions are in `cstar_rt.c`, the
  Windows ones in `runtime/cstar_rt_win.c` (v0.4), which `cstar_rt.c` includes
  last and only on Windows, so `<windows.h>` reaches nothing else. On Windows
  no libcurl is linked yet; the HTTP builtins return status `0` with a message
  saying so (SPEC §10).

## The value model

```c
typedef struct cs_value {
  cs_tag tag;
  union { int64_t i; double d; bool b;
          struct { const char* p; size_t len; } s;     /* text and bytes */
          struct { int64_t start, stop, step; } r;     /* lazy range */
          struct cs_obj* o;                            /* heap objects */
          void* ptr; } as;                             /* ptr (SPEC §15.2) */
} cs_value;
```

A `cs_value` is a 32-byte tagged union passed and returned **by value**: the
tag (8 bytes with its padding), then a 24-byte union, whose widest member is the inline range
`{start, stop, step}`.
Tags: `CS_UNSET` (zero — the initial state of all static storage), `CS_NONE`,
`CS_INT`, `CS_FLOAT`, `CS_BOOL`, `CS_STRING` (this is *text*; UTF-8, may contain
NUL), `CS_BYTES`, `CS_RANGE`, then the heap tags `CS_LIST`, `CS_MAP`, `CS_SET`,
`CS_TUPLE`, `CS_FUNCTION`, `CS_CLASS`, `CS_EXCEPTION`, `CS_INSTANCE`,
`CS_BOUND_METHOD`, `CS_ITERATOR`, `CS_FILE`, `CS_FVEC`, `CS_IVEC`, the
immediate `CS_PTR`, and the internal sentinel `CS_MISSING`.

* `CS_PTR` (`ptr`, SPEC §15.2) keeps an address that native code returned in
  `as.ptr`. It is an immediate, not a heap object: the collector never traces
  it and it keeps nothing alive. `NULL` never becomes a `CS_PTR` (it converts
  to `None`). `==`, `is`, `hash` and `id()` use the address; `.address` reads
  it as a signed `int`. `cs_carg_ptr` / `cs_cret_ptr` convert at the native
  boundary.

* `CS_MISSING` marks an omitted argument slot in a function's `bound[]` vector;
  it must never reach a user operation (hitting one is reported as an internal
  error).
* `text` and `bytes` share one payload (`pointer + length`). Text is immutable;
  literals point at static storage, computed text at GC-registered buffers.
  `len`, indexing and slicing on text are code-point based; the runtime has a
  UTF-8 helper layer for that.
* `range` is three int64 fields — never materialised.

### Heap objects

Every non-scalar value points at a `cs_obj`, a tagged struct whose payload
depends on the kind:

| Kind | Payload |
|---|---|
| list, tuple | one growable array `{items, len, cap}` (tuples never grow) |
| map, set | one **insertion-ordered open-addressed hash table**: an append-only entry array (`key`, `val`, `hash`, `used`) plus an index table; deletes leave tombstones so order stays stable. Sets ignore `val` |
| function | `{ cs_funmeta* meta, cs_cell** env, env_n }` |
| class | `{ name, is_exc, methods table }` — builtin exception classes and user classes share it |
| exception | `{ class, message, line }` |
| instance | `{ n_slots, shape, class, more }`, 32 bytes, then `n_slots` attribute values in the same block — [Instances and shapes](#instances-and-shapes) |
| bound method | `{ receiver, function }` |
| iterator | pointer to malloc'd iteration state (only programs that call `iter()` allocate one) |
| file | `{ FILE*, binary, writable, path, next_open }` |
| buffer | `{ len, data }` in `as.vec` — `data` is a `calloc` of at least one byte that never moves; a leaf payload whose storage the sweep frees (SPEC §15.5) |
| process | `{ pid, open, h }` — `h` is the Windows process `HANDLE` (unused on Linux, where `proc_open` only runs the access check); a leaf payload; `close()` and the sweep close an open handle (SPEC §15.6) |
| fvec, ivec | `{ len, data }` — `data` is a 64-byte-aligned lane buffer (`double*`/`int64_t*`, capacity rounded up to a multiple of 8, **not** zero-filled — every producer fills `[0, len)` and nothing reads past `len`). A **leaf** payload: the GC marks the object but never traces into `data`; the sweep parks the buffer in the lane-buffer reuse pool (below) rather than freeing it |

Equality is total (`cs_equal` never raises); hashing follows it, so `1` and
`1.0` collide on purpose and `True` does not. Unhashable kinds raise
`unhashable type: '<t>'`.

### Instances and shapes

An instance keeps its attribute **values**; the **names** are in a *shape*, an
immutable list of names. Every instance of the program that got the same
attributes in the same order points at the same shape. Attribute *i* of the
shape is value *i* of the instance. An instance with two attributes takes 128
bytes with its block header, and each further attribute 32.

* **Adding an attribute** moves the instance to the shape with that name at the
  end (`cs_shape_child` finds or makes it). All instances start at one empty
  shape, whatever their class: methods are looked up through the class, never
  through the shape.
* **Room.** A block's size is fixed when the instance is made. The class
  remembers the most attributes one of its instances had (`as.cls.slots`, from
  2 to 12) and gives new instances that many value slots. Later values go to
  `more`, a `malloc`'d array.
* **Limits.** A shape has at most 64 names and 256 shapes made from it, a
  program at most 4096 shapes, and a name built at run time (`setattr`) joins a
  shape only up to 256 bytes. So a program that uses attributes like map keys
  cannot fill the memory with shapes.
* **Table mode.** An instance past a limit, or one that lost an attribute to
  `delattr`, has `shape == NULL` and a table of its own in `more`, with names
  and values in insertion order. It stays in that mode.
* **Attribute sites.** `cs_getattr_lit` and `cs_setattr_lit`, which the
  generator emits for `obj.name`, give every site in the program a static cache
  (`cs_ic`): the shape it saw last and the attribute's index, and for a write
  that adds the attribute, the shape after it. A hit is one comparison and one
  load. Shapes are never freed, so an equal pointer always means the same
  names, and the caches need no clearing when the collector runs.
* **The collector** marks an instance's class and its values. It has nothing to
  do for shapes: their names are literals of the program or copies the shape
  owns.

## Functions, closures, and the call ABI

Every function — top-level, nested, method — has the signature
`cs_value f(cs_value* bound, cs_cell** env)`. A `cs_funmeta` (static const, one
per declaration) records name, parameter names, required count, a default mask,
and vararg/kwarg flags. Function **values** are `{meta, env}`.

* **Static calls** (callee known at compile time) skip the binder: the call site
  fills `bound[]` itself. Arity errors were already compile errors.
* **Dynamic calls** use `cs_call`, which binds positionals then names, collects
  extras into a fresh list (`*args`) or map (`**kwargs`), and raises the binding
  errors with the exact documented wording.
* **Defaults** arrive as `CS_MISSING` and are evaluated by the callee's entry
  code, per call, in parameter order — so they are fresh each call and may read
  globals and earlier parameters.
* **Closures**: a captured local lives in a heap `cs_cell { cs_value v; }`
  created in the enclosing function's prologue, initialised to `unset` so the
  used-before-assignment guard still applies. A nested function's `env` is an
  array of cell pointers; capture is transitive.
* **Pinned bindings** (`variable.`) use program-lifetime statics, or an
  *immortal* cell when also captured ([cross-scope access](../reference/cross-scope-access.md)).

## Garbage collection (SPEC §7.3, contract m2c §1)

A **non-moving mark & sweep** collector over a registry of blocks.

* **Blocks.** Every heap allocation that outlives its operation — objects,
  text/bytes buffers, closure cells — is a block: a 32-byte header (`next`,
  `prev`, size, allocation generation, kind, mark) followed by a 16-byte-aligned
  payload. Static literals and builtin singletons are never registered. Because
  nothing moves, `is` identity stays valid across collections.
* **Small blocks: size-class pages.** A block of at most 512 bytes, header
  included, is a slot in a 64 KiB page. All slots of a page have one size (a
  multiple of 16 bytes, from 48 to 512), and pages are 64 KiB aligned, so
  masking a payload's address gives its page. A new block takes the first free
  slot of its size class, or else the next unused slot of the class's newest
  page, or else a new page: no `malloc`, no `free`, no list to link into. Pages
  come straight from the OS (`mmap`, `VirtualAlloc`), on Linux next to each
  other, so that many pages stay few mappings. The
  header keeps the *requested* size, and that is what the trigger below counts,
  so pages do not move any collection.
* **Large blocks and list-only kinds.** Blocks above 512 bytes come from
  `malloc` and are linked in one list. So is every `file`, `socket`, `listener`,
  `process`, `app` and `buffer` object, whatever its size: sweeping those closes
  or releases something outside the heap, and the list keeps allocation order.
* **Which text is on the heap.** A text value may point at a static literal or
  at a heap block (kinds `CS_GC_TEXT`/`CS_GC_BYTES`), and it marks a block only
  when its pointer is exactly the start of that block's payload.
  `cs_gc_is_heap_text` answers this without reading behind an unknown pointer.
  It looks the pointer's page up in a small set of page addresses. If the page
  is ours, the slot's position and kind decide; otherwise it asks a second set,
  which holds the payloads of large text blocks. This is why every producer
  must allocate through `cs_gc_buf(CS_GC_TEXT/…)`, never the value tag (passing
  the value tag hid the buffer from the collector — fixed, with
  `tests/cases/gc_text_liveness.cst` as the regression).
  Text slices copy; text/bytes iteration pins the source object (`it.src`),
  so a cursor cannot outlive its buffer.
* **Roots.** (1) the global root vector (one pointer per program global, handed
  to `cs_init`); (2) **shadow-stack frames** — each generated function registers
  the addresses of all its locals and temporaries with `cs_frame_begin` and pops
  them on every return path. A captured variable's slot is the address of the
  value inside its cell, and the collector then keeps the whole cell
  (`cs_gc_mark_slot`): at a function's entry the cells exist before any closure
  holds them (`tests/cases/gc_closure_cells.cst`); (3) the *protect stack* (`cs_gc_protect`) for values
  that live only in C locals across a safe point, such as a callee's `bound[]`
  vector; (4) in-flight exception handler values; (5) the builtin exception-class
  singletons; (6) the immortal pinned cells.
* **Safe points.** Collections happen *only* at `cs_gc_maybe()` calls: function
  entries, loop back-edges (omitted for allocation-free bodies) and top-level
  statement boundaries — never in the middle of a runtime operation. So no
  runtime function needs to defend against a collection.
* **Trigger.** `cs_gc_maybe` collects when registered bytes exceed a limit that
  starts at 1 MiB and is reset after each collection to twice the live size (never
  below 1 MiB). `collect()` forces a collection. A vector's lane buffer counts
  toward these registered bytes (added in `cs_vec_alloc`, subtracted on sweep) —
  the ~250 B `cs_obj` header alone is invisible, so a loop churning 64 MB
  vectors would otherwise never cross the floor, never collect, and leak + re-fault
  a fresh buffer every statement.
* **Lane-buffer reuse pool.** Vector lane buffers (≥ 64 KB) are not returned to
  the allocator on sweep; they are parked in exact-size buckets and handed
  straight back out by the next `cs_vec_alloc` of the same capacity. This
  removes the per-statement `mmap`/`munmap`/page-fault round-trip that dominated
  fused kernels on 64 MB working sets (the kernel itself runs at DRAM speed;
  re-faulting a fresh buffer every pass does not). Parked buffers may hold stale
  bytes — safe because every producer fills `[0, len)` and nothing reads past
  `len`; the pool's total is capped so a program touching many distinct large
  sizes cannot pin memory.
* **Large-block parking.** Dead large blocks of the churn-prone kinds (lists,
  tuples, functions, iterators, fvec/ivec objects, TEXT/BYTES payloads) are
  parked in exact-(size, kind) buckets instead of being `free`d, and the next
  `cs_gc_new_full` of the same shape takes them back. A parked block is off the
  list, so the tracer and the sweep never see it. The pool is capped by both
  block count and total bytes, so a program that churns many sizes and stops
  cannot pin memory.
* **Reuse and the code-point memo.** Whichever way a block is reused, its whole
  header is written again (a reused text never inherits a stale
  spare-capacity flag), and every TEXT/BYTES block gets a new allocation
  generation. The memo is keyed on (payload, length, generation), so it can
  never answer for the block's next life (`tests/cases/gc_slot_reuse.cst`).
* **Mark.** Iterative with an explicit worklist (no C-stack recursion on deep
  structures). Cycles are collected like any garbage. Every heap-object tag
  reachable from a root marks its block — including the leaf kinds with no
  members to trace: an open file (`CS_FILE`) and a boxed iterator
  (`CS_ITERATOR`) must be marked or the sweep closes the handle / frees the
  source out from under a live reference (both tags were once missing from
  the mark switch — fixed, with `tests/cases/gc_roots.cst` as the regression).
* **Sweep.** Walks the pages, then the list. In a page, a dead block releases
  what it owns (member arrays, iterator state, lane buffers into their pool) and
  its slot becomes free; the free lists are rebuilt in address order, so new
  blocks fill old pages first. A page with no live block leaves its class and
  goes to a cache of empty pages, from which any class can take it. After a
  sweep the cache keeps as many pages as are in use, and at least 64 (4 MiB):
  the heap may double before the next collection, so about that many are needed
  again. The rest go back to the OS. On the list, dead
  blocks are parked or freed, and files, sockets and processes are closed. The
  number of dead blocks is what `collect()` returns. The trade-off: a sweep
  looks at every slot a page has ever handed out, free ones included, so a
  program that shrinks from many small blocks to a few scattered ones keeps
  paying for those pages. A free slot costs one header read.
* **Not provided:** finalizers, weak references, heap introspection.

Why the discipline matters: generated code clears temporaries at statement
boundaries and registers every temp, so the collector's view of liveness is exact
at every safe point. Inside loop bodies the eager clear is skipped — emission is
A-normalized (every temp is assigned before its next read), so the statement-tail
`cs_unset()` there is a dead store on the back-edge path, and a registered slot
holding a stale pointer is only ever *marked* (never swept-then-read) at a
collection; the trade is that one extra iteration of garbage stays pinned.

## Native code and the GC

> **Status:** SPEC §15.7, for 0.5. The C-function path (`cfunc`, Phase 12), `extern` with `ptr`
> (Phase 13, Linux and Windows), `buffer` (14-01) and `process` (14-02) are implemented on the
> development branch. The
> prototypes in `tests/spikes/interop/` check each rule against the collector.

The interop design rests on three properties the collector already has:
- **It does not move objects.** A pointer into a block stays valid while the block is marked.
- **It collects only at safe points** (`cs_gc_maybe`): function entries, loop back-edges and
  statement boundaries. A collection never starts in the middle of a runtime operation.
- **Liveness is exact at a safe point.** Every live value is in a registered slot, the root
  vector or the protect stack.

Native code adds no safe point. That is the reason for the 0.5 rule "C cannot call back into cstar"
(SPEC §15.9): a callback would put a safe point inside a C frame, while C holds pointers in C
locals that the collector cannot see.

The generated shape of a native call, and the rule each step keeps:

| Step | What happens | Why it is safe |
|---|---|---|
| 1. arguments | The `cs_value` arguments are in the caller's registered temporaries, as for any call. They stay there until the statement ends. | A `bytes` pointer handed to C points into a marked block, and a `buffer` pointer into storage its marked object owns, for the whole call. |
| 2. checks | Every argument's type, range and NUL bytes are checked, left to right, **before** any copy. | A raise leaves nothing allocated; the error names the leftmost bad argument. |
| 3. copies | Each `text` becomes a NUL-terminated copy (`cs_carg_text_copy`): in the wrapper's 64-byte stack buffer when it fits, else in a fresh `CS_GC_TEXT` block. Either way one protect-stack entry is pushed (the block, or `None`), and the wrapper pops them all after step 5. | C never sees text storage: a text slice has no terminator. A collection can run only while later copies are allocated, and the earlier copies are protected by then. |
| 4. call | The C body or the typed function pointer runs. | No safe point can run: no allocation through the collector and no callback. |
| 5. result | A `text` result is validated as UTF-8 and copied into a fresh `CS_GC_TEXT` block (`cs_cret_text`, through `cs_text_from_c`). Numbers are boxed. `NULL` gives `None`. Then the copies' protect entries are popped. | The copy is made before the next safe point, so C may reuse its own buffer. No safe point lies between the pop and the wrapper's return. |

Further rules:
- **The value kinds that cross.** `bytes` storage is passed without a copy and is read-only to C.
  It is either a static literal or a `CS_GC_BYTES` block that the argument marks, because slices
  copy and the value's pointer is always the block base. `buffer` storage is a separate
  `calloc` of at least one byte, so even an empty buffer has an address: the `CS_BUFFER` object
  (a leaf, its `as.vec` holding length and storage) owns it, its size counts toward the
  collection threshold, the sweep frees it, and it never moves. It is passed without a copy, and
  C may write it.
  `buffer.ptr()` and any `ptr` result are plain addresses: they are not traced and keep nothing
  alive.
- **C must not store cstar values or pointers.** Text and bytes pointers are valid for the call
  only. A buffer pointer is valid while the program keeps the buffer reachable, and the program
  is responsible for that if C keeps the address.
- **`cstar_raise` from C** longjmps to the nearest handler, like any runtime error. The handler
  restores the frame and protect depths it recorded. The native frame is simply abandoned, so a
  `malloc` that the body has not freed leaks, which is documented. The wrapper's own text copies
  cannot leak: they are collector blocks on the protect stack, so the handler's protect-depth
  restore drops them and the next collection frees them. (The Phase 11 prototype used `malloc`,
  which the longjmp skipped; `gc_cfn_text` raises 200,000 times with a 1 KiB argument and checks
  that resident memory stays flat.) `cstar_raise` is a static wrapper over `cs_native_raise`,
  which maps a `NULL` class to `RuntimeError`, a `NULL` message to empty text and invalid UTF-8
  bytes to U+FFFD, then raises at `cs_native_line`, the line of the cstar call.
- **OS handles.** A `process` object's handle (`CS_PROCESS`, Windows only) is closed by the
  sweep, like an open file (`CS_FILE`); `gc_proc_handles` opens 20,000 processes without closing
  them and checks the handle count stays bounded. `CS_BUFFER` and `CS_PROCESS` are in the mark
  switch, the lesson of `tests/cases/gc_roots.cst`. Library handles are process-wide and never
  closed.
- **Process memory.** `cs_os_proc_open` / `cs_os_proc_read` / `cs_os_proc_write` are
  `/proc/<pid>/mem` (opened and closed at once, only for the access check) and
  `process_vm_readv`/`process_vm_writev` in `cstar_rt.c`, declared there because the runtime is
  compiled with `_POSIX_C_SOURCE`; `OpenProcess` and `ReadProcessMemory`/`WriteProcessMemory`
  in `cstar_rt_win.c`. A short transfer is a failure. A read goes into a `malloc` scratch first,
  so a failed read allocates nothing through the collector. Both OSes stop a write at the first
  bad page and keep what they wrote, so a write reads the range first and, if the write fails,
  writes the original bytes back.
- **Loading libraries.** Each `extern` library is a static `cs_extlib` in the generated program
  (its first string for messages, the file names to try on this OS, and a handle that starts
  `NULL`). `cs_extern_sym(lib, c_name, line)` opens the library on its first use, trying each
  name in order, then resolves the symbol. A failure raises the SPEC §15.8 `OSError` (the list of
  names tried is a protected GC text while the message is built). A library that did load stays
  loaded, and the declaration's slot stays `NULL`, so the next call retries the load or the lookup. The OS half is `cs_os_lib_open` / `cs_os_lib_sym`: `dlopen(RTLD_NOW |
  RTLD_LOCAL)` and `dlsym` in `cstar_rt.c`, `LoadLibraryExW` and `GetProcAddress` in
  `cstar_rt_win.c`. No OS error text (`dlerror`, `GetLastError`) reaches a message.

`tests/spikes/interop/gc_stress.c` forces a full collection *inside* a native call, then allocates
same-size blocks to reuse anything swept. None of the 2000 calls loses an argument. The mutation
build, with one root removed, loses all 2000, so the check can see a missing root.

## Exceptions (SPEC §6.10, contract m2c §2)

* A **handler stack** of `cs_handler { jmp_buf env, frame depth, protect depth,
  call depth, pending value, kind }` — `setjmp`/`longjmp`, no threads.
* A `try` lowers to a `setjmp` landing pad in the *generated* function (a
  `setjmp`'d frame must not have returned). `cs_try_enter` pushes the handler
  recording the current shadow-frame and protect-stack depths; `cs_throw` pops
  it, **restores those depths** (so the GC's view stays consistent after the
  unwind), stores the exception and `longjmp`s.
* `cs_runtime_error_as(class_name, line, fmt, …)` is how runtime code raises a
  mapped exception. `cs_runtime_error(line, fmt, …)` raises `RuntimeError`.
* With an **empty handler stack**, `cs_throw` runs the *uncaught printer*:
  `<file>:<line>: runtime error: <message>` on stderr, then `exit(1)`. The class
  name is intentionally not printed — this keeps the uncaught format
  byte-identical to the pre-exception milestones.
* A **line number says which file it is.** The lines of all source files are
  counted in one row: the program's own file first, then each imported file in
  load order. So every `int line` argument, and the line kept in an exception, an
  HTTP route or a static folder, is enough to name the file, at no cost while the
  program runs. Generated code hands the table of files over with
  `cs_source_files` (only when there are imports), and `cs_line_file` turns a
  number back into file and line. Everything that prints an error place must use
  it. The number itself must never reach the user.
* Twelve builtin classes are created as singletons in `cs_init`. Matching
  (`cs_exc_matches`) is **exact identity** of the exception's class pointer — no
  inheritance exists.
* `finally` is lowered by the compiler, not the runtime: it duplicates the body
  onto normal, `break`/`continue`/`return`, and unwind edges.

Every runtime error — including the `int()`/`float()` text-parse failures —
reaches user code through this machinery as a catchable instance.

## Classes and instances (SPEC §5.12)

A class value owns a method table (`name → function`). `cs_class_call`
constructs an instance and, if `__init__` exists, calls it with the instance
prepended; reading `obj.name` checks instance fields, then methods (yielding a
bound method), else raises `AttributeError`. Attributes are plain table entries;
there is no descriptor protocol, inheritance or class attribute. Classes,
instances and bound methods are unhashable.

A positional method call in the program has a static cache at its site
(`cs_mc`): the shape and class it saw last and the function that ran. When both
match, `cs_call_method_ic` calls the function directly: the shape says that no
attribute hides the method, and the site was filled only because the call has
exactly the method's parameters, so there is no lookup and no binding. Other
receivers take the ordinary path, which fills the cache when it may.

Unlike shapes, classes and functions are collected, and their addresses used
again. The collector therefore empties every filled site whose class it is about
to free, after marking and before the sweep. The caches are not roots: keeping
the class alive would change what `collect()` returns.

## Iteration

One protocol (`cs_iter_*`) serves `for`, destructuring, `in`-style helpers and
the parity builtins. It iterates `range` lazily, `text` by code point, `bytes` as
ints, sequences by element, maps by key and sets by element; boxed iterators
(`iter()`/`next()`) wrap the same state. Mutation during iteration is undefined.

## Builtins and methods

* Each Python-parity builtin is one exported `cs_builtin_<name>`; the fifteen
  original builtins have dedicated `cs_builtin_*` entry points too. The slot
  layouts are generated from `src/builtins.h` at compile time, so the runtime
  receives fixed slots with `cs_missing()` for omitted optionals.
* The five vector builtins (`fvec`, `ivec`, `fvec_fill`, `ivec_fill`, `dot`)
  are `cs_builtin_*` entry points registered with the original-15 name rules
  (call-only, positional-only); every vector operator and reduction is
  hand-vectorized as explicit `cs_vd`/`cs_vi` lanes (`CS_VW` per target
  feature, scalar tail) — never left to the auto-vectorizer — and `sum`/
  `min`/`max` take direct lane walks over `fvec`/`ivec` arguments.
* Methods on builtin types dispatch through `cs_call_method` by receiver tag and
  method name (list/map/set/text/bytes/file families).
* `globals()`, `locals()`, `vars()`, `dir()` receive a **`cs_name_slot` table built
  at the call site**; the runtime never inspects live frames.
* `format()` is a self-contained implementation of a documented subset of
  Python's format mini-language; `repr`/`ascii` have their own escaper.
* Open files are tracked in a registry so exit and the GC sweep close them.

### Output fast path (`print`, `input`)

`print()` formats the five common scalar cases (int/float/bool/None/text)
without any heap allocation: ints go through `cs_itoa_ll` (byte-identical to
`snprintf("%lld")`, unsigned-space negation for `INT64_MIN`) and floats through
a fixed stack buffer, and the bytes land in a runtime-owned 256 KB line buffer
(`CS_OUT_CAP`) that is flushed with a raw `write(1)`. The buffer is flushed
**at the end of every `print` when stdout is a TTY** (SPEC §5.11.5 Python
`line_buffering=True` parity), before `input()` blocks on a prompt, and from an
`atexit` hook covering `main` return and `exit(1)` — so program output order is
unchanged and byte-identical. The uncaught-error printers flush stdout before
writing to stderr so a crash message can never jump ahead of pending output.
A hard signal (SIGPIPE/abort/segv) loses the unflushed tail — the same
contract C's stdio has. Complex types (list/map/…) still build a display
buffer; only its formatting of scalars is cheaper. Net effect: 1M
`print(a)` runs 0.21s → 0.069s on the reference machine — faster than a C
`printf` reference loop ([optimization §2](../performance/optimization.md)).

## Inline fast paths in the header

`cstar_rt.h` defines `static inline` helpers so the C compiler can fold them
into generated code: `cs_guard`, `cs_truthy`, the shadow-stack frame push/pop
(`cs_frame_begin`/`cs_frame_end`), the protect-stack push/pop
(`cs_gc_protect`/`cs_gc_unprotect`), the dynamic numeric operators
`cs_add_f … cs_ne_f` (identical tag checks to the out-of-line versions, falling
back on any mismatch), and the native-int helpers (`cs_nabs`, `cs_npow`,
`cs_nmin`, `cs_nmax`, `cs_nread_g`, …) used by the native lane. Behaviour is
bit-for-bit the same as the slow path; only the call disappears
([optimization §2, §4](../performance/optimization.md)).

## Reading the source

`cstar_rt.c` is organised in banner-commented sections, in this order:
process state → GC state → exception state → error reporting → helpers → GC
registry and heap-object layout → mark & sweep → arithmetic/comparison/equality
→ `print` → UTF-8 and display → input/time/clock → range, truthiness, `**`,
bitwise, membership, iteration → hashing and the ordered table → exceptions →
collection constructors → classes → length/index/slice/destructuring/comma-join →
original builtins → function values and the binder → method dispatch (list, map,
set, text, bytes) → the Python-parity builtins (repr/ascii, files, format,
reflection, identity, iteration, numeric, text/number conversion, slices, stubs).
`grep -n '^/\* ---- ' runtime/cstar_rt.c` prints the table of contents.
