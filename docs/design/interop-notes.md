# Native interop: design notes (v0.5)

> **Status:** design record for [SPEC §15](../../SPEC.md#15-native-interop-v05), written in plan
> 11-01 (December 2026). This page is informative; SPEC §15 is the normative text. The design
> was settled after prototypes of each mechanism ran.

## The three decisions

These were settled on 2026-12-15, before the design was written.

| Question | Chosen | Rejected, and why |
|---|---|---|
| How is C written inside a program? | **C-bodied functions** with typed parameters (`cfunc`) | **`c:` blocks that read and write cstar variables.** A block would need a C view of any cstar variable: its tag, boxing, and whether it is a native-int lane slot or a cell. It would also let C hold pointers across safe points. A function boundary keeps one conversion point and an exact GC story. |
| How are shared libraries called? | **Typed `extern` declarations**, compiled to C prototypes and typed function pointers, loaded with `dlopen`/`LoadLibraryExW` | **A runtime loading API** (`lib = load("m"); lib.call("cos", 1.0)`) **or libffi.** Both box every argument at run time and dispatch on types per call. libffi would also be a third-party library to bundle on Windows. Declarations give compile-time arity and type errors and full C speed. |
| What memory can be touched? | **The own process through `buffer`**, and **other processes** through `proc_open` | **The own process only.** That rules out the security-tooling use cases (inspecting and patching another process) that motivated the milestone. Other processes cost little more, because both OSes have a direct API. |

## Prototype results

`bash tests/spikes/interop/run.sh` was run on Ubuntu 24.04 with clang 18 and llvm-mingw 20261104.
Each prototype is hand-written C in the shape the generator will emit, linked against the real
runtime (`build/cstar_rt.o`), and built with `-Wall -Wextra -Werror`.

| Prototype | Linux | Windows | Findings |
|---|---|---|---|
| `c_function` | ✅ runs, output matches | ✅ builds | The `cs_value` → C conversions are a few lines each. A text that is a slice has no terminator, so a copy is required (a 64-byte stack buffer covers the common case). Checking all arguments before any copy keeps raises leak-free. |
| `extern_call` | ✅ | ✅ builds | `dlopen` is in glibc ≥ 2.34 itself, so no `-ldl` is needed (the packaged driver already requires 2.34). After the first call, a call through the typed pointer costs the same as a direct call: 10.6–10.8 ns vs 9.9–10.5 ns per `cos` call over 50 M calls, within noise. `libm.so` is a linker script on glibc and cannot be `dlopen`ed, which is why `"m"` and `"c"` are aliases for the versioned sonames. |
| `buffer` | ✅ | ✅ builds | A non-moving GC block keeps its address across `collect()`. Typed access via `memcpy` needs no alignment, and `__builtin_bswap64` gives the `_be` variants. The prototype borrows the `ivec` kind for storage; Phase 14 adds its own kind. |
| `procmem` | ✅ (as root: a forked child, then an unprivileged probe) | ✅ builds (opens itself) | Opening `/proc/<pid>/mem` read-only runs the kernel's ptrace check without reading, so a refusal shows up at `proc_open` on both OSes. `process_vm_writev` refuses a read-only page (EFAULT). `WriteProcessMemory` is known to succeed on some read-only pages, a documented OS difference. |
| `gc_stress` | ✅ 2000/2000 arguments intact with a collection forced inside each call; the mutation build loses 2000/2000 | ✅ builds | The existing frame and temp-slot discipline is enough. Native calls need no new GC mechanism, only the rule that native code has no safe point. |

**Not run yet:** the Windows executables. This machine has no Windows; they run in Phase 13's CI
job or on the Windows PC. The `.expected` files are Linux output. Windows output is expected to
differ only in the library candidates, in `procmem` opening its own process, and possibly in the
read-only-page write.

## Findings that shaped §15

- **Lazy loading with retry.** A library loads at the first call of one of its functions, not at
  start-up. A program can then carry blocks for both OSes, or for optional libraries, and test
  them with `try`/`except OSError`. The prototype retries a failed load at every call. That costs
  a filesystem probe per failing call, which matters only for a program that keeps calling a
  missing library.
- **No `PATH` or current-folder search on Windows.** `LOAD_LIBRARY_SEARCH_DEFAULT_DIRS` is the
  same rule the driver already uses for `clang` (PROJECT decision 2026-11-17). It means that a
  `cstar run` program, which runs from the cache folder, finds a DLL next to its `.cst` file only
  by path. Hence the rule that a relative path with a folder part is resolved from the source
  file's folder at compile time.
- **Phase 12 must close a leak gap.** If a C body calls `cstar_raise`, the longjmp skips the
  wrapper's `free` of heap text copies (texts of 64 bytes or more). See
  [runtime.md § Native code and the GC](../internals/runtime.md#native-code-and-the-gc).
- **One runtime entry is missing.** No public function copies a C string into a GC text. The
  prototype goes through `decode()`; Phase 12 adds `cs_text_from_c`.
- **`u64` results** above 2⁶³−1 raise instead of wrapping. cstar has one 64-bit signed `int`, and
  a silent sign flip in a security tool is worse than an error. `read_i64` gives the bit pattern.

> **Note (2026-12-18, plan 12-02):** both Phase 12 items above are closed. Long text copies are
> collector blocks on the protect stack instead of `malloc`, so a `cstar_raise` longjmp drops them
> with the handler's protect-depth restore (`tests/cases/gc_cfn_text.cst` checks that memory stays
> flat). `cs_text_from_c` is in the runtime. The findings above are kept as they were recorded.

## Settled at the design checkpoint (2026-12-16)

The draft was approved as written. These were its open choices:

1. **Keyword spelling:** `cfunc` / `cinclude` / `extern`, all contextual, none reserved. The
   alternatives considered were `native` and `c_include`.
2. **Byte order:** `buffer` is little-endian by default (the host order on both supported OSes and
   in most file formats), with `_be` variants for big-endian.
3. **No `ptr` arithmetic and no `ptr` from `int` in 0.5.** Undefined behaviour stays reachable only
   by writing C or a wrong declaration. Raw own-process access is therefore not possible from
   cstar code alone; it can be revisited after 0.5.
4. **Scope cuts:** callbacks, structs, variadic functions and threads stay out of 0.5 (§15.9).

Also approved: lazy library loading with an `OSError` at the call (retried); Windows searches only
the program's folder and System32; `u64` results above 2⁶³−1 raise.

## Implementation plan

The roadmap split for Phases 12–14:

| Plan | Scope |
|---|---|
| 12-01 | `cinclude` and `cfunc`: lexer capture of the raw C body, parser and semantic checks, codegen (static C function + wrapper, `#line`), the §15.2 conversions incl. `cs_text_from_c`, `cstar_raise`, the leak-free raise path; editor words; tests |
| 13-01 | `extern` blocks: library-name rules, lazy load and resolve, typed pointers, the `ptr` type, errors; Linux tests with libc/libm and a test `.so` built by the harness |
| 13-02 | Windows parity: `LoadLibraryExW` rules, the prototypes and new cases run in CI on Windows, a test `.dll` |
| 14-01 | The `buffer` type: its heap kind, methods, indexing and slicing, `bytes(b)`, passing to C, GC marking and sweep |
| 14-02 | Process memory: `proc_open` and the `process` object, Linux and Windows, permission tests in CI (containers, where ptrace rules are controllable) |

> **Note (2026-12-19, plan 13-02):** Windows parity is done through the real cases: the Windows
> harness builds the test library as `cstest.dll` with the SDK's clang, every `cfn_`/`ext_`/`ptr_`
> case runs through `cstar.exe`, and three end-to-end checks prove the search rules (program
> folder and System32 only), the retry and the run-cache key. Those cases supersede the
> `c_function` and `extern_call` prototypes, so the prototypes were not run on Windows; `buffer`
> and `procmem` are checked with Phase 14.

> **Note (2026-12-18, plan 13-01):** two §15.4 points were settled while implementing `extern` on
> Linux, and SPEC states both. **A suffix filters paths too.** The library-name table applies its
> first matching row, so `"lib/x.so"` is tried only on Linux and `"lib/x.dll"` only on Windows;
> only a path with no OS suffix is tried on both. One block can then name a library for each OS.
> **Arguments are checked before the library loads.** The wrapper checks every argument, then
> binds the symbol, then copies text, so an argument error is the same whether the library is
> present or not, and a failed load has no copies to release. The same plan found that the run
> cache reused a program compiled under another entry path, so runtime errors named that path;
> the key now covers the entry path as given and the resolved relative library paths (§14.7).
> The table above is kept as planned.
