# Code generation

What `src/codegen.cpp` emits, how to read it, and how to look at it. The
normative contract is SPEC §11.3 (and the stage contracts it cites); this page
adds a worked example and the naming conventions.

## A complete worked example

Source:

```python
total = 0
n(square):
    return n * n

main:
    for i in range(1, 4):
        total += square(i)
    names = ["a", "b"]
    print("total:", total, names)
```

Running it prints `total: 14 [a, b]`. Below is the real output of the `0.2.1`
generator, **abridged for readability** — repeated temporaries are elided with
`/* … */` and the overflow-safe loop-step expression is shown in prose — with
explanatory comments added:

```c
#include "cstar_rt.h"

static cs_value cs_g_total;                 /* one static per global; zero-init == unset */
static cs_value cs_g_i;                     /* the for-loop target is a global here */
static cs_value cs_g_names;
static int64_t cs_ng_i CS_UNUSED = 0; static char cs_ngok_i CS_UNUSED = 0;   /* native-int lane for `i` */

static cs_value cs_fn_square(cs_value* bound, cs_cell** env) CS_UNUSED;
static const char* const cs_mpn_cs_fn_square[] = { "n" };
static const cs_funmeta cs_meta_cs_fn_square CS_UNUSED =
    {"square", cs_mpn_cs_fn_square, 1u, 1u, 0ull, false, false, cs_fn_square};

static cs_value cs_fn_square(cs_value* bound, cs_cell** env) {
  cs_value cs_l_n = cs_unset();             /* parameter materialised from bound[] */
  cs_value cs_t0 = cs_unset(); /* … cs_t1, cs_t2: GC-visible temporaries */
  cs_value* cs_slots[] = { &cs_l_n, &cs_t0, &cs_t1, &cs_t2 };
  cs_frame cs_fr;
  cs_frame_begin(&cs_fr, cs_slots, 4u);     /* shadow-stack frame: GC roots */
  cs_gc_protect(bound, 1u);
  cs_gc_maybe();                            /* safe point at function entry */
  cs_l_n = bound[0];
  cs_gc_unprotect(1u);
  cs_t0 = cs_guard(cs_l_n, "n", CS_SCOPE_LOCAL, 3);   /* used-before-assignment check */
  cs_t1 = cs_guard(cs_l_n, "n", CS_SCOPE_LOCAL, 3);
  cs_t2 = cs_mul_f(cs_t0, cs_t1, 3);        /* inline numeric fast path; 3 = source line */
  cs_frame_end(&cs_fr);
  return cs_t2;
}

static void cs_main_block(void) {
  /* … temporaries and a frame, as above … */
  cs_t3 = cs_range3(cs_int(1LL), cs_int(4LL), cs_int(1), 6);
  int64_t cs_iv0 = cs_t3.as.r.start;       /* `for … in range(…)` is open-coded */
  for (; (step > 0) ? (cs_iv0 < stop) : (cs_iv0 > stop); cs_iv0 = /* overflow-safe step */) {
    cs_ng_i = cs_iv0; cs_ngok_i = 1;      /* bind the loop variable natively */
    cs_t7 = cs_guard(cs_g_total, "total", CS_SCOPE_GLOBAL, 7);
    { cs_value cs_t9[] = { cs_int(cs_nread_g(cs_ng_i, cs_ngok_i, 7, "i")) };
      cs_t8 = cs_fn_square(cs_t9, NULL); }   /* direct call: callee known statically */
    cs_t10 = cs_add_f(cs_t7, cs_t8, 7);
    cs_g_total = cs_t10;
    cs_t7 = cs_unset(); cs_t8 = cs_unset(); cs_t10 = cs_unset();   /* clear temps so the GC can reclaim */
    cs_gc_maybe();                          /* loop back-edge safe point */
  }
  cs_t11 = cs_list_of((cs_value[]){ CS_STR("a"), CS_STR("b") }, 2u);
  cs_g_names = cs_t11;
  /* … */
  { cs_value cs_args[] = { CS_STR("total:"), cs_t12, cs_t13 }; cs_print(cs_args, 3, 9); }
}

static cs_value* const cs_groots[] = { &cs_g_total, &cs_g_i, &cs_g_names };

int main(int argc, char** argv) {
  cs_init(argc, argv, "demo.cst", cs_groots, 3u);   /* path, args, GC root vector */
  cs_frame cs_fr; cs_frame_begin(&cs_fr, NULL, 0u);
  cs_gc_maybe();
  cs_g_total = cs_int(0LL);                          /* top-level statements, in order */
  cs_gc_maybe();
  cs_main_block();                                   /* `main:` runs in place */
  cs_frame_end(&cs_fr);
  return 0;
}
```

What to notice:

* **One static per global**, zero-initialised — and zero *is* the `unset` tag, so
  "used before assignment" falls out for free.
* **Every function has the uniform ABI** `cs_value f(cs_value* bound, cs_cell** env)`
  (SPEC §11.3). A call site with a known callee fills a stack `bound[]` and calls
  directly; the callee's entry code materialises defaults and the empty
  vararg/kwarg containers. A `cs_funmeta` describes name, parameters and
  defaults for dynamic calls and error messages.
* **Every fallible operation takes the source line** as its last argument —
  that is where `file:LINE: runtime error:` comes from.
* **Temporaries are explicit and rooted.** Each function registers all its local
  and temporary slots in a `cs_frame` so the collector can find live values, and
  clears temporaries at statement boundaries so dead values are collectible.
* **Safe points** (`cs_gc_maybe()`) sit at function entries, loop back-edges and
  top-level statement boundaries — and are **omitted** where a loop body is
  proven allocation-free.
* **`for … in range(…)` becomes a C `for`** with saturating step arithmetic
  (no signed-overflow UB), and `i`, a proven integer, is stored in a native
  slot (`cs_ng_i`) — the "native-int lane".
* **Int-lane-viable functions get a native twin.** Beside the uniform ABI, a
  function whose every binding is a proven integer (params guaranteed int by
  the call site, locals by the lane analysis, all returns int-shaped, definite
  return) is also emitted as `static int64_t cs_fn_<name>_i(int64_t …)` — no
  bound vector, no local `cs_value` slots, no boxing; the body compiles to
  plain C int64 arithmetic. Static call sites whose arguments are all
  int-shaped call the twin; every other call site keeps the dynamic entry
  point, so float/string behavior is bit-identical (the call-site gate is the
  whole type contract). Mutual recursion closes through a monotone fixpoint.
* **`main:` is just `cs_main_block()`**, called at its textual position among
  the top-level statements.

## Naming conventions in generated C

A name from the program comes last, after a prefix that only this kind of name
has. A suffix after it, or a name of the generator's own behind such a prefix,
can be equal to another name of the program (`fib` and `fib_i`; a global named
`roots`).

| Prefix | Meaning |
|---|---|
| `cs_g_<name>` | a global (module-level) variable; also listed in `cs_groots` |
| `cs_l_<name>` | a local or parameter |
| `cs_t<N>` | a compiler temporary (registered in the frame) |
| `cs_fn_<name>` | a function (`cs_fn_` is also the `c_name` set by the semantic pass) |
| `cs_meta_…`, `cs_mpn_…` | the function's `cs_funmeta` and its parameter-name array |
| `cs_ng_<name>`, `cs_ngok_<name>` | native-int global slot + its "assigned" flag (no flag when every read is proven to come after an assignment) |
| `cs_fni_<name>` | the native int-lane twin of `cs_fn_<name>` (int64 params → int64 result) |
| `cs_fnb_<name>` | the body of `cs_fn_<name>` with C parameters, for direct calls |
| `cs_iv<N>` | the induction variable of an open-coded `range()` loop |
| `cs_lr<N>_<r>`, `cs_lk…`, `cs_lm…` | object number lane *N*: what it knows about object *r*, that object's attribute names, the methods called on it |
| `cs_lo<N>_<r>`, `cs_la<N>_<r>_<a>`, `cs_ln<N>_<k>`, `cs_ld<N>` | the same lane's pointers to the object's values and to one attribute, its number temporaries, and whether it ran |
| `cs_cv_<name>` | a captured (boxed) local's heap cell |
| `cs_p_<len>_<fn>_<name>` / `cs_px_<len>_<fn>_<name>` (`<len>`: length of `<name>`) | program-lifetime storage for a binding pinned by `variable.` (plain / immortal-cell shape) |
| `cs_main_block` | the lowered `main:` body |

### Imported declarations

The generator never sees an `import`: the linker ([modules](../guide/modules.md))
has already flattened the module graph and renamed every imported declaration to
an internal identifier of the form `__csm<id>_<name>`. Those names flow through
the ordinary manglers, so an imported function becomes `cs_fn___csm1_greet`,
an imported class keeps its `__csm1_` prefix in `cs_class_new`, and an imported
global becomes `cs_g___csm1_PREFIX`. The prefix keeps two modules that both
define `greet` distinct. Imported module top-level statements are emitted at
their import position (module initialization); an imported module's `main:`
block is dropped. Unused imported declarations pruned by `run`/`build` are
absent from the AST, so no C is emitted for them at all. In `check` mode nothing
is pruned, but code generation does not run.

## How constructs lower

| Source | Lowered form |
|---|---|
| `a + b`, `a < b`, … | `cs_add_f` / `cs_lt_f` … inline fast path with out-of-line fallback; native-int operands use plain C arithmetic with cstar's wrap/sign rules |
| `x` (global/local read) | `cs_guard(slot, "name", scope, line)` unless definite assignment proves the guard unnecessary |
| `f(args)` to a known function | stack `bound[]` + direct `cs_fn_f(bound, env)`; arity/named checks already done at compile time |
| `f(args)` to an int-lane-viable function over int-shaped positional args | `cs_int(cs_fni_f(args…))` — the call runs in the callee's int64 lane; anything else (floats, named args, defaults) keeps the dynamic form |
| `f(args)` otherwise | `cs_call(fnv, posvals, npos, argnames, nnamed, line)` — binds at run time |
| `obj.m(args)` | `cs_call_method_lit(line, "m", obj, args, nargs)` — a macro that gives each site a [static cache](runtime.md#classes-and-instances-spec-512) of the last class and its method; with named arguments `cs_call_method(obj, "m", args, nargs, argnames, nnamed, line)` |
| `obj.attr` / `obj.attr = v` | `cs_getattr_lit` / `cs_setattr_lit` — macros that give each site a static cache of the last [shape](runtime.md#instances-and-shapes); a miss calls `cs_getattr_miss` / `cs_setattr_miss` |
| `a is b` | `cs_bool(cs_identical(a, b, line))` |
| `[..]`, `{..}`, `(..)` | `cs_list_of`, map/set/tuple constructors from compound-literal arrays |
| `print(…)` | a local array + `cs_print(arr, n, line)` |
| Python-parity builtin | one direct `cs_builtin_<name>(…)` call; unused builtins emit nothing |
| `fvec(…)`, `ivec(…)`, `fvec_fill(…)`, `ivec_fill(…)`, `dot(a, b)` | one direct `cs_builtin_*` call (the original-15 lowering, arity already checked) |
| `x = a * b + c` where `x`/`a`/`b`/`c` are slots the fvec analysis proved `fvec`/`ivec`-only | a **fused kernel block**: each operand read once into a temp, one `cs_fvec_new`/`cs_ivec_new`, a lane loop (`CS_VW` vector loads + store) followed by a scalar tail, then one slot store — no intermediate vectors (`analyze_native_fvecs`, [performance §12](../performance/optimization.md)) |
| `if`/`while`/`switch` | C control flow; `switch` is a first-match chain; conditions use total `cs_truthy` |
| `for x in range(…)` | open-coded C `for` (above) |
| `for x in other` | the runtime iteration protocol |
| a `for` body that only does arithmetic on object attributes | emitted twice: [the object number lane](#the-object-number-lane), then the ordinary body |
| `try`/`except`/`finally` | a C scope holding a `cs_handler` and `setjmp` landing pad; `finally` bodies are duplicated onto each exit edge |
| `class C: …` | `cs_class_new(name, line)` bound to the global, then `cs_class_add_method(...)` per method |
| nested `name(params):` declaration | a C function taking the closure `env`; captured locals live in `cs_cell`s; closures are built in the enclosing function's prologue |
| `variable.<q> x` | direct read/write of the pinned static (or the module global) |

### The object number lane

```python
for a in accounts:
    a.visits = a.visits + 1
    s = s + a.balance * a.rate - a.number % 3 + a.fee()
```

The ordinary code asks the same questions at every operation: does this object
have the shape I know, which method is this, int or float? `ObjectLane` in
`src/codegen.cpp` emits such a body twice. The fast copy asks once, at the top
of the pass, and then runs on `cs_num` temporaries (a type and 64 bits) with
the methods' bodies in place of the calls. If an answer does not fit, the
ordinary copy runs the pass from its start.

**What is accepted.** A straight-line body in a function, made of `x = e`,
`r.name = e`, their `+=`, `-=` and `*=` forms, and `r.m(…)` on its own. *x* is a
dynamic local, *r* the loop variable or another local that the body does not
assign. *e* is built from int and float literals, locals, `r.name`, `+`, `-`,
`*`, unary `-`, `%` by an int literal, and `r.m(…)`, where the method's body
obeys the same rules and may end in `return e`. At most 4 objects, 16
attributes and 8 calls. Everything else (`if`, `while`, `/`, comparisons,
module-level loops, a loop in a `finally` body) gets the ordinary code only.

**What is checked, and why:**

| Check | Without it |
|---|---|
| the object is an instance with the known shape | the slot index means another attribute, or none |
| its class has exactly the method that was compiled in (only when the body calls one) | another class's method would have to run |
| its block has room for every attribute used | the first instances of a class keep later values in `more`; the lane would read past the block |
| every value that is read before the body writes it is an int or a float | the operation would have to raise, or join texts |
| for `%`: every value the left side is computed from is an int | a float `%` raises |

The rules that make the two copies equal:

* **No check follows a write**, and nothing after the checks can raise, allocate
  or call. A pass runs in one copy from start to end.
* **Two variables may hold one object.** A write to `r.name` makes the lane load
  `q.name` again for every other object *q*. Whether that value is an int is then
  unknown, so a body that uses it with `%` is declined.
* **The arithmetic is that of `cs_add_f` and friends.** Float `+` and `*` are
  single machine instructions (`cs_num_fadd`, `cs_num_fmul`): a product and a
  sum are rounded separately, and of two NaNs the left one stays, whose sign a
  program can print. Written as C, clang would swap the operands.
* **An inlined call has no entry safe point** (contract m2c §1.4, amendment of
  2026-12-23). The loop's own safe point stays.

What a lane knows about an object is one static `cs_lane` record, filled by
`cs_lane_miss` in the runtime when an object does not match. A loop over objects
of many shapes would fill it at every pass, so only the misses 1, 2, 4, 8, … do.

## Inspecting generated C

The driver deletes `gen.c` after linking (a "zero junk" property), so to read the
output of a particular program either build with a `clang` shim, or watch the
scratch directory:

```bash
mkdir -p /tmp/shim /tmp/cap
cat > /tmp/shim/clang <<'EOF'
#!/bin/sh
for a in "$@"; do case "$a" in */gen.c) cp "$a" /tmp/cap/gen.c ;; esac; done
exec /usr/bin/clang "$@"
EOF
chmod +x /tmp/shim/clang
PATH=/tmp/shim:$PATH build/cstar build prog.cst -o /tmp/prog && less /tmp/cap/gen.c
```

(Adjust `/usr/bin/clang` to your `clang`.) The generated file compiles with empty
stderr. A clang warning located in `gen.c` is a bug in the generator. A warning
that names a `.cst` file comes from a C body (`cfunc`, SPEC §15.3) and belongs to
the program.

## C functions

A program with a `cfunc` or `cinclude` gets a native prelude after the runtime
include, and a program with neither emits none of it:

1. `<stdint.h>`, `<stddef.h>`, `<stdbool.h>`, `<string.h>`, then every
   `cinclude` in first-seen order: system headers by name, local headers by
   absolute path (`/` separators), each once;
2. `cstar_raise`, a `static` wrapper over `cs_native_raise` marked unused;
3. each C body as a `static` C function, under `#line <n> "<file>.cst"`. Its
   closing `}` gets a `#line` naming the body's last line, then numbering
   returns to `gen.c`.

Each `cfunc` also gets a wrapper with the ordinary `(bound, env)` ABI. A call
site stores its line in `cs_native_line` first, which the wrapper's errors and
`cstar_raise` use. The wrapper runs in a fixed order: check every argument left
to right (types, ranges, NUL bytes; nothing allocated yet), make the `text`
copies (`cs_carg_text_copy`, one protect entry each), call the body, convert
the result, then `cs_gc_unprotect` the copies and return. A `bytes` parameter `d`
becomes `const uint8_t* d, size_t d_len`. A wrapper without `text` parameters
has no copy or unprotect step. cfuncs stay out of the int, bulk and
try-elision lanes.

### extern declarations

An `extern` block (SPEC §15.4) parses into one `FuncDecl` per declaration,
marked extern in its `CFuncInfo` (the C symbol and a shared `ExternLib`
record), so calls, arity, named arguments and the lane exclusions are those
of a cfunc. The driver expands each library string into file names for its
own OS (`resolve_extern_libraries` in `src/modules.cpp`) and resolves relative
paths from the declaring file's folder; those resolved paths are part of the
run-cache key. The native prelude then gets, for each library that a
surviving declaration uses:

1. a names array `cs_xn<N>` and
   `static cs_extlib cs_xl<N> = {"<first string>", cs_xn<N>, <count>, NULL};`
   (`NULL` and a count of `0u`, with no array, when every string was skipped
   on this OS);
2. per declaration, a typed slot `static <rt> (*cs_xp_<name>)(<types>);`,
   named after the declaration's generated function (`cs_fn_<name>`), so
   `<name>` is the cstar name, the alias when given, mangled in a module.
   `bytes` maps to `const void*`, `text` to `const char*`, `ptr` to `void*`
   and every other type to its C type; no parameters is `(void)`.

There is no C body. The wrapper keeps the cfunc order and binds between the
checks and the copies: check every argument; then
`if (cs_xp_<n> == NULL) { void* cs_p = cs_extern_sym(&cs_xl<N>, "<C name>", cs_ln); memcpy(&cs_xp_<n>, &cs_p, sizeof cs_p); }`;
then the `text` copies; the call through `cs_xp_<n>`; the result conversion
(`cs_cret_ptr` for `ptr`); the unprotect. Binding after the checks is what
makes an argument error independent of the library's presence, and binding
before the copies means a failed load has nothing to unprotect. A `bytes`
argument passes only its pointer. `cs_extern_sym` raises the §15.8 `OSError`
and leaves the slot `NULL`, so the next call tries again.

## Rules the generator must keep

These are the invariants that make the output safe; they are why changes to
`codegen.cpp` are validated against the full suite and byte-identical A/B runs
([performance §9](../performance/optimization.md)):

1. Every function forward declaration precedes any definition (forward calls and
   mutual recursion).
2. Every runtime-failing operation receives the source line, as the number that
   `at(loc)` gives and never as `loc.line`: in a program with imports the lines of
   all files are counted in one row, so the number also says which file it is
   (the uncaught printer in [runtime](runtime.md)). `loc.line` is only for `#line` and for the generator's own messages.
3. Reads of globals/locals are guarded unless definite assignment proves
   otherwise.
4. Generated temporaries are cleared at statement boundaries; every live value is
   in a registered frame slot, a registered global root, or the protect stack at
   every safe point.
5. `return` paths pop the frame; `try` lowering keeps frame/protect depths
   restorable.
6. Output must match C semantics *and* cstar semantics for integer edges
   (wrap, division/modulo signs, `MIN / -1`).
