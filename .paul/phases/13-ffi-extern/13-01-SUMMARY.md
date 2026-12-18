---
phase: 13-ffi-extern
plan: 01
subsystem: compiler + runtime + driver (native interop)
tags: [interop, extern, ptr, dlopen, ffi, run-cache, gc]

requires:
  - phase: 12-c-functions
    provides: "the cfunc wrapper and conversion layer (cs_carg_*, cs_cret_*, protected text copies, cs_native_line), cinclude, the local-header cache key"
  - phase: 11-interop-design
    provides: "SPEC §15.4 and the extern prototype (lazy dlopen, typed pointers)"
provides:
  - "extern blocks on Linux (SPEC §15.4): typed declarations called through typed C function pointers bound at the first call; the library-name table; lazy load with retry; the §15.8 OSErrors"
  - "the ptr type (SPEC §15.2) in extern and cfunc: CS_PTR immediate, display, .address, equality/hash by address, never traced"
  - "run-cache key covers the entry path as given and the resolved relative library paths (SPEC §14.7): fixes a cached program compiled under another path"
  - "tests/ffi/: a test library the harness builds before every run (git-ignored tests/cases/lib/ffi/)"
  - "the Windows loader (LoadLibraryExW/GetProcAddress), cross-compiled only"
affects: [13-02 Windows parity, 14-01 buffer, 14-02 process memory]

tech-stack:
  added: []
  patterns:
    - "an extern is a FuncDecl whose CFuncInfo is marked extern (C symbol + shared ExternLib), so calls, arity, named arguments and the lane exclusions are the cfunc ones"
    - "wrapper order for externs: check → bind → copy → call → result → unprotect; binding after the checks makes argument errors independent of the library, binding before the copies leaves nothing to release on a failed load"
    - "per-library static cs_extlib + per-declaration typed slot cs_xp_<cstar name>; cs_extern_sym raises and leaves the slot NULL, so the next call retries"
    - "cache-key material appended only when present (libs:), plus path: for every program (every cached program rebuilt once)"

key-files:
  created: [tests/ffi/cstest.c, tests/ffi/build.sh, "tests/cases/{ext_errors,ext_libc,ext_modules,ext_names_still_free,ext_spec_example,ext_types,ptr_value,gc_ext_ptr,rt_ext_arg,rt_ext_load}.cst", "tests/cases/err_ext_*.cst (11)", tests/cases/lib/ext_mod.cst]
  modified: ["runtime/cstar_rt.{h,c}", runtime/cstar_rt_win.c, "src/{ast.h,parser.cpp,semantic.cpp,ctypes.h,codegen.cpp,modules.h,modules.cpp,main.cpp}", tests/run_tests.sh, SPEC.md, .gitignore, Makefile, docs/guide/native-interop.md, "docs/internals/{code-generation,runtime}.md", docs/design/interop-notes.md, "docs/development/{building-and-testing,editor-extension}.md", "editors/vscode/{src/extension.js,syntaxes/cstar.tmLanguage.json,snippets/cstar.json,test/smoke.js}", CHANGELOG.md, CLAUDE.md]

key-decisions:
  - "cs_extern_sym(lib, c_name, line) has no cstar-name parameter: no §15.8 OSError names the cstar function"
  - "the extern slot is named after the declaration's generated function (alias, module mangling), the bind passes the C symbol"
  - "the names-tried list in a load error is a protected GC text, dropped by the handler's protect-depth restore"

patterns-established:
  - "a native-interop case that needs a real library calls tests/ffi/cstest.c; build it once with `bash tests/ffi/build.sh` to run the case alone"
  - "cache-key checks get a mutation confirmation: the check must fail with the key part removed"

duration: about 3 h 10 min of commit time (2026-12-18 16:02 → 19:13 +0530), over two sessions
started: 2026-12-18T10:32:47Z
completed: 2026-12-18T13:49:31Z
description: "extern blocks and the ptr type run end to end on Linux: typed declarations called through lazily bound typed pointers, the §15.4 library-name rules, the §15.8 errors with retry, ptr values in extern and cfunc, and a run cache keyed on the entry path and resolved library paths"
type: Summary
about: "cstar"
---

# Phase 13 Plan 01: extern blocks and ptr on Linux Summary

**SPEC §15.4 runs on Linux. The §15.4 example prints `1.0 6 7` as written (its libcrypto block is never called,
so it runs without libcrypto). Extern declarations call libc, libm and a test library through typed C function
pointers bound at the first call, as fast as a cfunc in a 10 M-call benchmark. A failed load raises the §15.8 `OSError` and is retried at the next call. `ptr`
is a real value in extern and cfunc alike, and only `buffer` still gives the interim error. The run cache no
longer serves a program compiled under another path.**

## Performance

| Metric | Value |
|--------|-------|
| Duration | about 3 h 10 min of commit time (plan 16:02, last task 19:13 +0530), two sessions |
| Tasks | 3 of 3 (all auto) |
| Files | 100 changed (+1871/−71); 26 non-test files (+1057/−65); 21 new cases + 1 fixture |
| Speed (informative) | 10 M `cos` calls: extern 0.37 s, cfunc 0.36–0.37 s (same result `-544020.191354`) |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: extern calls work for every C type | Pass | ext_types (every integer width at its limits, f32 rounding, bool, None results, text in/out incl. multi-byte, slices and ≥ 64 B, NULL → None, bytes with an explicit `usize` length, ptr through a counter object new/next/free, NULL ↔ None); ext_libc (`"c"`/`"m"`, `abs as c_abs`, an int for a float parameter, named arguments, `f = cos`, lists of externs); ext_modules (a module's relative library path from its own folder, the same C symbol in two modules, an unused import pruned); ext_spec_example prints `1.0 6 7`; `build` == `run` for all 10 new run cases |
| AC-2: lazy load, retry, §15.8 errors | Pass | ext_errors (missing bare library raised twice with the exact message, missing relative path, missing symbol in `m`, `.dll`-only block → `(no file name for this OS)`, a never-called block, a TypeError before any load); CLI check `extern_retry` (the library appears between two calls); rt_ext_load and rt_ext_arg (uncaught: `<file>.cst:<call line>: runtime error: …`, exit 1) |
| AC-3: compile-time checks | Pass | err_ext_* (11): empty block at the `extern` word, nested, unknown type, untyped parameter and default with the alias in the message, `*args`, bytes/buffer result, None parameter, C keyword, duplicate (two declarations, a declaration and a function, two aliases), arity and named arguments; ext_names_still_free (`extern` as a variable, call, parameter and map key next to a real block); err_cfn_not_yet now buffer only |
| AC-4: ptr is a value | Pass | ptr_value (`<ptr 0x1000>` / `.address` 4096, `(void*)-1` → `<ptr 0xffffffffffffffff>` / −1, `type()` → `ptr`, ==/!=/`is` by address, == against other types False, hash, map keys and set members, truthy, the existing TypeErrors for `<` and `+`, None → NULL); gc_ext_ptr (100 000 fake addresses across repeated `collect()`); ptr from externs in ext_types |
| AC-5: the run cache keys on what is baked in | Pass | CLI check `source_path_cache` (each path printed, reruns are cache hits) fails on the 12-02 driver, confirmed; `extern_cache` (one text in two folders, each library's own tag; a `build` run from `/`) fails with the `libs:` material removed, confirmed |
| AC-6: nothing else regresses | Pass | A/B over the 426 earlier cases against `/root/p1301/cstar-base`: only err_cfn_not_yet differs, which Task 1 changed on purpose; `make` (runtime touched) and `make windows` warning-free; runtime cross-compiled with llvm-mingw `-Wall -Wextra -Werror`; gen.c of ext_types and ptr_value without warnings under the driver's flags (see Deferred for a pre-existing `-Wall` warning); smoke and check_docs pass |

## Verification (on the final tree, during APPLY; nothing but docs changed after)

- `make`: warning-free after touching codegen, modules, main and the runtime. `make windows`: warning-free.
- `x86_64-w64-mingw32-clang -std=c11 -Wall -Wextra -Werror -c runtime/cstar_rt.c`: clean.
- `make test`: **467 passed, 0 failed** (447 cases + 20 CLI checks).
- `node editors/vscode/test/smoke.js`: **1473/1473** (28 new extern/ptr checks; snippet count 30).
- `python3 tests/check_docs.py`: **367 links, 0 broken; 62 samples passed, 1 skipped (no-run)**. At UNIFY,
  after the doc corrections below: `--links` 367, 0 broken.
- gen.c of ext_types: slots `static <rt> (*cs_xp_<name>)(<types>)`, `cs_xl0` with the Linux file name only,
  wrapper order check → bind → copy → call → result → unprotect. ext_libc and ext_modules at UNIFY: the
  slot follows the alias (`cs_xp_c_abs` binds `"abs"`) and module mangling (`cs_xp___csm1_cst_i32`).
- `grep "not supported yet"` over SPEC, docs and src: only `buffer` (plus an unrelated, superseded m2b row).
  `grep "Coming in 0.5: .ptr"` over the editor: nothing.

## Accomplishments

- **cstar programs can call shared libraries directly.** There is no foreign-function library and no runtime
  loading API: a declaration compiles to a typed C function pointer. After the first call, 10 M `cos`
  calls took as long as through a cfunc.
- **Loading behaves the same whether or not the library is present.** Arguments are checked first, a failed
  load is an ordinary catchable `OSError`, and the next call retries, so `try`/`except` can test for a library.
- **A real cache bug is fixed with regression checks that can fail.** Both new key checks fail against the
  broken key.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Task 1: SPEC, the extern front end, the ptr value | `88732af` | feat | SPEC §5.1/§5.11.5/§14.7/§15.2/§15.4; ExternLib + extern CFuncInfo; `parse_extern_block` sharing the cfunc parameter loop; semantic checks; CS_PTR in every tag switch; cfunc ptr conversions; ptr_value, gc_ext_ptr, err_ext_* (11), err_cfn_not_yet |
| Task 2: extern codegen, loader, test library, cache key | `6095a8b` | feat | `resolve_extern_libraries`, `path:`/`libs:` key material, `cs_extlib`/`cs_extern_sym`, `cs_os_lib_*` (POSIX + Windows), prelude slots and the extern wrapper branch, tests/ffi/, 8 cases + fixture, 3 CLI checks |
| Task 3: docs, editor, changelog, gates | `1b8286f` | docs | Guide sections (extern, library names, matching C declarations, ptr, Windows), internals, design note, test docs, CLAUDE.md, CHANGELOG; editor hover/completion/snippet/grammar/declaration scan + smoke |

Plan: `d6a3a25`. State: `1953a9a` (applied). The UNIFY commit follows this summary.

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `SPEC.md` | Modified | status note, `ptr` in §5.1/§5.11.5, `.address` in §15.2, the suffix/path rule and argument-before-load in §15.4, the key in §14.7 |
| `src/ast.h`, `src/parser.cpp`, `src/semantic.cpp`, `src/ctypes.h` | Modified | the extern front end; the interim check is `buffer` only |
| `src/modules.{h,cpp}`, `src/main.cpp` | Modified | library-name expansion per OS, relative paths from the declaring file, `path:`/`libs:` key material |
| `src/codegen.cpp` | Modified | ptr conversions; extern prelude (`cs_xn`/`cs_xl`/`cs_xp_`) and wrapper branch |
| `runtime/cstar_rt.{h,c}`, `runtime/cstar_rt_win.c` | Modified | CS_PTR, `cs_ptr`/`cs_carg_ptr`/`cs_cret_ptr`, `cs_extlib`/`cs_extern_sym`, `cs_os_lib_open`/`cs_os_lib_sym` |
| `tests/ffi/cstest.c` (102 lines), `tests/ffi/build.sh` (16) | Created | the test library and its build (`CST_TAG`, out-dir) |
| `tests/run_tests.sh`, `.gitignore`, `Makefile` | Modified | builds the library first; `source_path_cache`, `extern_cache`, `extern_retry`; ignore + clean `tests/cases/lib/ffi/` |
| `tests/cases/` | Created | 21 cases + `lib/ext_mod.cst` |
| `docs/…`, `editors/vscode/…`, `CHANGELOG.md`, `CLAUDE.md` | Modified | as listed in Task 3 |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| `cs_extern_sym(lib, c_name, line)`, without the planned `fn` argument | The §15.8 load and lookup messages name the library's first string and the C symbol, never the cstar name | One argument fewer, no behaviour change |
| Slots named after the generated function, binds by C symbol | Aliases and module mangling keep two declarations of one symbol apart (ext_modules) | Documented in code-generation.md at UNIFY |
| Names-tried list as a protected GC text | No fixed-size buffer; the handler's protect-depth restore drops it after the raise | Same scheme as the 12-02 text copies |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 2 | Doc accuracy, fixed at UNIFY |
| Scope changes | 2 | No behaviour change (a dropped argument, a case moved between task commits) |
| Deferred | 2 new + 2 carried | Logged in STATE.md |

**Total impact:** the plan was executed as written. Two internals-doc sentences were wrong and were corrected at
UNIFY.

### Auto-fixed Issues

**1. Docs: runtime.md stored `ptr` in the wrong field**
- **Found during:** UNIFY (reconciling the Task 3 docs against the code)
- **Issue:** the CS_PTR note said the address is kept in `as.i`, and the value-model listing lacked the member;
  the runtime uses `void* ptr` (`as.ptr`)
- **Fix:** `as.ptr` in the note and `void* ptr;` in the listing. The loader paragraph now says that a library
  that did load stays loaded when its symbol lookup fails ("changes nothing" was not exact)
- **Files:** `docs/internals/runtime.md`
- **Commit:** the UNIFY commit

**2. Docs: the extern slot name was ambiguous in code-generation.md**
- **Found during:** UNIFY
- **Issue:** `cs_xp_<name>` did not say which name; a block with no file for this OS emits no array
- **Fix:** the slot follows the generated function (alias, module mangling), checked in the gen.c of ext_libc
  and ext_modules; `NULL` and `0u` when every string was skipped
- **Files:** `docs/internals/code-generation.md`
- **Commit:** the UNIFY commit

### Scope changes

- `cs_extern_sym` has no `fn` parameter (see Decisions).
- `ext_names_still_free` was planned in Task 1 but landed in the Task 2 commit: it calls a real extern block,
  which runs only once extern code generation exists.

### Deferred Items

- **New:** the native-int lane can emit `cs_nl_<v>`/`cs_nl_ok_<v>` that are set but never read
  (`-Wunused-but-set-variable` under `-Wall -Wextra`, e.g. a `for i in range(n)` loop whose body never reads `i`). The 12-02
  driver emits the same; the driver doesn't pass `-Wall`, so no user sees it. Found while inspecting gen.c of ext_types.
- **New (planned):** the Windows suite fails the ext cases until 13-02 (test DLL, Windows harness, CI).
- **Carried:** cfn_* cases and the interop prototypes on Windows (→ 13-02); quick-reference.md §20 stale.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| Two first-draft smoke assertions were wrong: `abs` is a builtin and is always offered as a function; the smoke tokenizer does not apply patterns inside captures | The alias check uses `fmod as fmodulo`; the `ptr` highlighting check asserts on the ctype regex. The extension was not changed for them |
| A block-scoped `cs_value` passed to `cs_gc_protect` in `cs_extern_sym` looked like a dangling root | Not a bug: the protect stack copies the values (`memcpy`), and the allocation reserves the NUL. No change |

## Next Phase Readiness

**Ready:**
- 13-02 starts from a complete Windows loader (`cs_os_lib_open`/`cs_os_lib_sym` with `LoadLibraryExW`),
  library expansion that already knows the Windows names, and cases that already name both spellings.
  `cstest.c` already has a `CST_EXPORT` macro that is `__declspec(dllexport)` on `_WIN32`.
- 14-01 (`buffer`) inherits the extern single-pointer rule (`void*`) and the interim check's last branch.

**Concerns:**
- The Windows CI job will be red on the ext cases if this branch is pushed before 13-02.
- ext_errors is not OS-neutral yet: `ext_errors.out` lines 1–2 print the Linux names tried
  (`libnosuch_cstar_lib.so, nosuch_cstar_lib.so`), and the relative-path check expects `(tried /`, where
  Windows has a drive letter and tries `nothing.dll`. 13-02 must make these lines OS-neutral, or give
  Windows its own expectation. `rt_ext_load.err` matches only up to `(tried`, which works on both.
- The guide's OSError sample prints the Linux names tried. check_docs runs only in the Linux CI job.

**Blockers:** None.

---
*Phase: 13-ffi-extern, Plan: 01*
*Completed: 2026-12-18*
