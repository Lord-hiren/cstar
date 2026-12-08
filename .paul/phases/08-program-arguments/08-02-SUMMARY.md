---
phase: 08-program-arguments
plan: 02
subsystem: language
tags: [builtins, argv, environment, semantic, linker, runtime, windows, vscode]

requires:
  - phase: 05-platform-layer
    provides: platform_win.cpp's UTF-16 argv handling and argument quoting (append_quoted)
  - phase: 06-portable-runtime
    provides: the cs_os_* layer (POSIX in cstar_rt.c, Windows in cstar_rt_win.c)
provides:
  - args() — a new list of the program's arguments (argv[1..]) as text
  - env(name[, default]) — read-only environment lookup
  - shadowable builtin names (SPEC §3.5): builtins that give way to any user binding
  - per-module builtin marking in the linker (`__csb_<name>`)
affects: [09-cross-platform-ci, 10-release, editor]

tech-stack:
  added: []
  patterns:
    - "Shadowable builtin: not in is_reserved; resolved at the `undefined function` fallback of resolve_call"
    - "Linker marks module-local builtin calls so flattening can't rebind them"

key-files:
  created: [tests/argenv/probe.cst, tests/argenv/expected.out]
  modified: [SPEC.md, src/semantic.cpp, src/modules.cpp, src/builtins.h, src/codegen.cpp, runtime/cstar_rt.c, runtime/cstar_rt.h, runtime/cstar_rt_win.c, src/platform_win.cpp, tests/run_tests.sh, tests/run_tests_windows.sh, editors/vscode/src/extension.js]

key-decisions:
  - "args() excludes argv[0]; env() is read-only with an optional default (your choice)"
  - "args/env are shadowable, not reserved, so *args and env = … keep working (your choice)"
  - "An imported module's args()/env() call is always the builtin, whatever the entry binds"
  - "Windows: arguments from CommandLineToArgvW, values from GetEnvironmentVariableW, both as UTF-8"

patterns-established:
  - "A Linux/Windows shared probe + expected.out (tests/argenv, like tests/http) holds both harnesses to the same bytes"

duration: ~3h
started: 2026-12-08T12:00:00Z
completed: 2026-12-08T15:00:00Z
description: "args() and env(name[, default]) on Linux and Windows, as shadowable builtins so *args keeps working; Linux fully verified, Windows written but not yet run"
type: Summary
about: "cstar"
---

# Phase 8 Plan 02: args() and env() Summary

**Programs read their arguments with `args()` and their environment with `env(name[, default])`. Both names stay free for user code, because a binding named `args` or `env` wins over the builtin. Linux is verified end to end. The Windows code and test are written but have not been compiled or run.**

## Performance

| Metric | Value |
|--------|-------|
| Duration | ~3 h (including the toolchain install on a new machine) |
| Tasks | 3 of 3 completed |
| Files changed | 61 (769 insertions, 63 deletions), outside `.paul/` |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: args() returns the arguments after the program | Pass | `argenv` check: `run` and the `build` executable both print `tests/argenv/expected.out` for `a "b c" "" -x --help héllo`, which matches Python's `sys.argv[1:]`. `bi_args_none`: `[]`, and each call returns a new list |
| AC-2: env() reads a variable or falls back to a default | Pass | `argenv`: a non-ASCII value, an empty value → `''`, unset → `None`/default. `bi_env_basic`: empty name, names with `=`, any default value, both TypeErrors |
| AC-3: Compile-time shapes | Pass | `err_bi_args_arity`, `err_bi_env_arity` (0 and 3 arguments), `err_bi_env_named`, `err_bi_args_read` (undefined variable) |
| AC-4: A user binding shadows the builtin | Pass | `bi_args_shadow` covers `*args`, a parameter, an enclosing local, a loop variable, a nested function, an import, and the builtin beside them. `bi_args_shadow_global` covers a global and a later top-level function. `rt_args_shadow_call` covers a non-function binding. `imp_args_builtin` covers a module's own calls. `fn_varargs` and `call_shapes_extra` pass unchanged |
| AC-5: Windows gives the same bytes as Linux | ✅ Pass (verified 2026-12-08 on the WSL machine, after a harness fix; see the addendum). At the time of writing: **Not verified** | Code written: `cs_win_utf8_argv`, `cs_os_getenv` (Windows), `-lshell32`, and the `argenv_utf8` end-to-end check in `run_tests_windows.sh`. This machine has no Windows or WSL and no llvm-mingw, so neither `make windows` nor `make test-windows` ran. Open item for the WSL machine |
| AC-6: Every gate passes; the surfaces agree | Pass (Linux) | After a clean rebuild: warning-free `make`, `make test` 403/0, smoke 1384/0, `check_docs` 336 links + 55 samples. SPEC, guides, CHANGELOG and editor say 80 builtins. `make test-windows`: see AC-5 |

## Accomplishments

- **Two builtins, SPEC first.** A new §5.11.10, plus updates to §1, §3.5, §5.11.1, §8, §9.2, §9.3, §10 and §12.
- **A new name category, the shadowable builtin** (§3.5). It needs no new compiler machinery: the call resolver
  already prefers every user binding, and `args`/`env` resolve to the builtin only at the point that used to report
  `undefined function`.
- **A bug in my first version, found by testing and fixed: shadowing was not per module.** When the entry file
  declared its own `env`, an imported module's call to the builtin `env()` was captured by the entry's function.
  The linker now marks such calls (`__csb_env`) and semantic maps the marker back to the builtin.
- **One probe for both OSes.** `tests/argenv/` holds both harnesses (Linux `run`/`build`, Windows `cstar.exe`
  `run`/`.exe`) to the same `expected.out`, the pattern `tests/http/` set.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Plan | `ff3ead0` | docs | the 08-02 plan |
| Task 1: SPEC | `aef45fe` | spec | §5.11.10, the shadowable-name rule, errors, Windows notes, counts |
| Task 2: compiler, runtime, tests | `51459de` | feat | semantic/linker/codegen/runtime (POSIX + Windows), 10 cases, the `argenv` checks |
| Task 3: editor, guides, counts | `fd4d2f4` | docs | `BUILTIN_DOCS`, grammar, call-position hover, 21 smoke checks, guides, CHANGELOG |
| State | `9ccdec4` | docs | apply complete |

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `SPEC.md` | Modified | normative text for args/env and shadowable names |
| `src/builtins.h` | Modified | `is_shadowable_builtin_name`, `kBuiltinMarker` (shared by semantic and the linker) |
| `src/semantic.cpp` | Modified | builtin at the undefined-function fallback; the marker; arity checks |
| `src/modules.cpp` | Modified | marks an imported module's unbound `args`/`env` calls |
| `src/codegen.cpp` | Modified | `cs_builtin_args` / `cs_builtin_env` calls |
| `runtime/cstar_rt.{c,h}` | Modified | `cs_builtin_args`, `cs_builtin_env`, POSIX `cs_os_getenv` |
| `runtime/cstar_rt_win.c` | Modified | UTF-8 argv from `CommandLineToArgvW`; `cs_os_getenv` via `GetEnvironmentVariableW` (**not compiled yet**) |
| `src/platform_win.cpp` | Modified | programs link `-lshell32` explicitly |
| `tests/argenv/*` | Created | shared probe + expected output |
| `tests/cases/*` (10 cases, 2 lib fixtures) | Created | see the AC table |
| `tests/run_tests.sh`, `tests/run_tests_windows.sh` | Modified | the `argenv` / `argenv_utf8` checks (16 CLI checks on Linux) |
| `editors/vscode/*`, `docs/development/editor-extension.md` | Modified | docs, grammar, `SHADOWABLE_BUILTINS`, hover only in call position |
| `docs/guide/*`, `docs/README.md`, `README.md`, `CLAUDE.md`, `Installing guide.md`, `CHANGELOG.md` | Modified | guides, counts (80 builtins, 403 = 387 + 16), Unreleased entry |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| `args()` without argv[0]; read-only `env(name[, default])` | Your choice; under `run`, argv[0] is a cache path | No program-name builtin, no setenv |
| Shadowable, not reserved | Your choice; `*args` is the documented idiom | Existing programs compile unchanged |
| Module-local builtin calls are marked in the linker | Flattening exposes a module to the entry's unmangled names (§14.3) | `imp_args_builtin` guards it |
| Windows uses `CommandLineToArgvW` (not the CRT's own `_wargv`) | It's the call the driver already uses, and `append_quoted` targets it; the two differ only for `""` inside quotes, which the driver never writes | Arguments the driver passes arrive unchanged |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 1 | Essential: shadowing was not per module |
| Environment | 1 | No Windows here: AC-5 unverified |
| Test design | 1 | 3 of 10 new cases pass on the old build by design |
| Scope reductions | 1 | No snippets for args/env |

**Total impact:** the Linux side is complete and tested. The Windows side is waiting for one run on the WSL machine.

### Auto-fixed Issues

**1. Module shadowing leak**
- **Found during:** Task 2, an ad-hoc test of a module calling `env("X", "d")` beside an entry `env(x):`.
- **Issue:** `function 'env' expects 1 argument(s), got 2`. The entry's function captured the module's call to
  the builtin.
- **Fix:** `modules.cpp` renames such calls to `__csb_<name>`, and semantic maps the marker back. The
  helper and marker are in `src/builtins.h`.
- **Verification:** the new `imp_args_builtin` fails on the old build and passes now; the arity error inside a
  module still names `'env'`.
- **Commit:** `51459de`.

### Other deviations

- **Machine:** this session ran on a plain Ubuntu 24.04 host, not the documented WSL. clang 18 and libcurl dev
  were installed with apt (your approval). There is no Windows and no llvm-mingw here, so the Windows code was
  written without being compiled (your choice: "write it, verify later").
- **Tests that pass on the old build:** the plan said every new case must fail on the old build.
  `bi_args_shadow_global`, `rt_args_shadow_call` and `err_bi_args_read` lock in *unchanged* behaviour, so they pass
  on the old build by design; their expectations were recorded from it. The other 7, including
  `imp_args_builtin`, fail on it.
- **Snippets:** none were added for args/env (optional per editor-extension.md).

### Deferred Items

- **Windows verification of 08-02** (AC-5): on the WSL machine, run `make windows`, `make sdk` and
  `make test-windows`, and expect `argenv_utf8` to pass. If only the `CSTAR_T2` (empty value) line differs, WSLENV
  is dropping empty variables, so fix the harness, not the runtime.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| `make` failed: no clang or libcurl dev on this machine | Installed with apt (approved); baseline 392/0 before any change |
| My first test passed `len` as a value (builtins are call-only) and read `env` before assigning it | Fixed the tests; the compiler was right |
| `import lib.envuse` without an alias leaves `lib` unbound | Used `import lib.envuse as eu` (§14 rule) |

## Next Phase Readiness

**Ready:**
- Phase 8's language surface is complete on Linux: BOM/UTF-16 sources (08-01), `args()`/`env()` (08-02).
- Phase 9 (cross-platform CI) gets a ready-made pair of OS-parity checks (`argenv`, `http_local`).

**Concerns:**
- AC-5 is unverified until a Windows run. The new Windows code (`cs_win_utf8_argv`, `cs_os_getenv`) has never
  been compiled.
- The 0.4.0-preview.1 packages predate both Phase 8 plans.

**Blockers:**
- None for planning Phase 9. A Windows run should come first, though: Phase 9 makes the Windows suite a CI gate.

## Addendum: Windows verification (2026-12-08, WSL machine)

AC-5 was checked after pulling `main` (`755837f`) on the WSL machine. It now **passes**.

| Check | Result |
|---|---|
| `make windows`, `make sdk` | warning-free; `cstar.exe --version` = `cstar 0.4.0-preview.1` |
| `make test-windows` | 387/387 cases. End-to-end 7/8 at first: `argenv_utf8` failed only on the empty `CSTAR_T2` line (`None` instead of `''`) |
| WSL interop | `CSTAR_T2="" WSLENV=CSTAR_T2 cmd.exe /c set CSTAR` shows no `CSTAR_T2`: WSLENV drops empty values (`" "` gets through) |
| Natively, outside WSL | Variables set inside Windows (`CSTAR_T2` present and empty, `CSTAR_UNSET` absent), raw command line `a "b c" "" -x --help héllo`. `cstar.exe run`, the built `.exe` and `cmd.exe /c cstar.exe run` all match `tests/argenv/expected.out` byte for byte |
| Harness fix | `tests/argenv/run_windows.ps1` starts the probe with the variables set inside Windows and a raw command line; `run_tests_windows.sh` uses it. Result: 387/387 + **8/8**, both outputs byte-identical to `expected.out` |

As this SUMMARY predicted, the runtime was right and the harness needed the fix. `cs_win_utf8_argv` and
`cs_os_getenv` (Windows) compiled with no warnings and behave as SPEC §5.11.10 says: an empty variable is `''`, an
unset one `None`.

---
*Phase: 08-program-arguments, Plan: 02*
*Completed: 2026-12-08 (Windows verified the same day)*
