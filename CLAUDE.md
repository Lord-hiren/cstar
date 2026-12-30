# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is

cstar (formerly Pentest) is a Python-like language for security tooling. The `cstar` toolchain (C++17, `src/`) translates a `.cst` program into **one C11 translation unit**, compiles it with `clang -O3 -march=native`, and links it against a C11 runtime (`runtime/cstar_rt.{h,c}`). There is no IR and no optimiser pass: every performance decision is made where C is emitted.

**Linux x86_64 and Windows x64** (Windows natively since 0.7.0: `make windows` cross-builds `build-win/cstar.exe` with llvm-mingw from `~/toolchains/llvm-mingw`; every test program passes through it via `make test-windows`; the HTTP builtins use WinHTTP there; `make sdk` assembles `build-win/sdk/`, a self-contained folder with `bin\cstar.exe` and a trimmed llvm-mingw clang in `toolchain\` (from the Windows-hosted llvm-mingw in `~/toolchains/llvm-mingw-win`), and the driver uses that bundled clang before `PATH`; `make dist` writes the release packages to `dist/`: a Windows setup `.exe` (NSIS, built in WSL by `makensis`) and zip, a Linux `.deb` and `.tar.gz` — `docs/development/building-and-testing.md` § "Building cstar.exe for Windows", § "Building the Windows SDK" and § "Building the packages"). The version string lives only in `src/main.cpp` (`kVersion`, now `0.7.0`); the Makefile reads it for package names. You need `clang`/`clang++`, GNU `make`, the libcurl dev headers (the runtime's `http_get`/`http_post` builtins use libcurl on Linux; `platform::program_link_args()` adds `-lcurl`) `git` for `cstar install`/`add`, and `python3` for `make test` (the `http_local` check's local server, `tests/http/`).

**Building from Windows:** use WSL (`Ubuntu-24.04`, which has clang 18, make, libcurl dev and python3 installed). Run commands from the repo root, because `wsl` starts in the current Windows folder (`/mnt/c/...`):

```bash
wsl -d Ubuntu-24.04 -- make
wsl -d Ubuntu-24.04 -- make test
wsl -d Ubuntu-24.04 -- bash -c 'build/cstar run tests/cases/NAME.cst </dev/null | diff tests/cases/NAME.out -'
wsl -d Ubuntu-24.04 -- python3 tests/check_docs.py
node editors/vscode/test/smoke.js      # runs natively on Windows
```

- **Line endings:** `.gitattributes` forces LF line endings; never convert files back to CRLF. CRLF breaks `tests/run_tests.sh` and every byte-exact `.out` comparison.
- **After a line-ending conversion:** `git status` may list unchanged files as modified, because git cached their old sizes. `git add -u` on those files refreshes the cache without staging any content.
- **The PATH after installing WSL:** a shell started before the WSL install may not have `wsl` on its PATH. Call `"C:\Program Files\WSL\wsl.exe"` directly in that case.
- **Baseline:** recorded results are in `.paul/phases/01-dev-environment-repo-hygiene/01-01-BASELINE.md`.

## Commands

```bash
make                                   # build/cstar (also precompiles + embeds the runtime)
make test                              # bash tests/run_tests.sh: builds the extern test library, then every tests/cases/*.cst + 57 CLI checks (~30 s; needs python3; a skipped check fails under CI=true)
make clean                             # rm -rf build build-win dist tests/cases/lib/ffi
make windows                           # build-win/cstar.exe (llvm-mingw cross-build; run it from WSL via interop)
make sdk                               # build-win/sdk/: bin/cstar.exe + toolchain/ (the bundled clang), README.txt, LICENSE.txt
make dist                              # dist/: Windows setup + zip, Linux .deb + .tar.gz, SHA256SUMS (needs nsis; LINUX_CSTAR= for a portable driver)
make sums                              # rewrite dist/SHA256SUMS (after signing the setup)
make winget                            # dist/winget/: winget manifests for the setup, then checked (needs python3-yaml; WINGET_URL=)
make test-windows                      # every case through the SDK's cstar.exe and clang from WSL (~20 s; TEST_JOBS=N)

build/cstar run  prog.cst [args]       # compile (content-hash cached) and run
build/cstar build prog.cst -o out      # native executable; default ./<basename> (no extension) in CWD
build/cstar check prog.cst             # lex+parse+link(strict)+semantic only, no clang; silent on success
build/cstar run                        # no file: runs ./index.cst (exit 2 if missing)

# Single test case (the harness has no filter): stdin is <name>.in or /dev/null
build/cstar run tests/cases/NAME.cst </dev/null | diff tests/cases/NAME.out -

node editors/vscode/test/smoke.js      # editor extension checks (no deps)
python3 tests/check_docs.py            # run every doc code sample + check links (not part of make test)
python3 tests/check_docs.py --links    # links/anchors only, instant
python3 tests/check_docs.py --samples docs/guide/language-tour.md
```

Before a change lands, `make && make test` and `node editors/vscode/test/smoke.js` should both pass. Exit codes: `0` ok, `1` compile or runtime error, `2` usage error.

**CI:** `.github/workflows/ci.yml` runs on pushes to `main`/`phase-*`, on PRs to `main` and on `v*` tags, in five jobs (plus `release` on a tag):
- `linux` (Ubuntu 24.04): four gates — a warning-free `make`, `make test`, the smoke test, `check_docs.py`;
- `dist`: on a `v*` tag first checks the tag against `make print-version`; the Linux driver built in an `ubuntu:22.04` container, then `make windows sdk dist` from cached llvm-mingw downloads, all warning-free; checks the five files, their sums and the `.deb`'s glibc 2.34 dependency; signs `cstar.exe`/`pathedit.exe` before `make dist` and the setup after it (SignPath with the `SIGNPATH_API_TOKEN` secret, else `tools/dist/windows/sign-test.sh`'s test certificate on branches and no signing on a tag; `docs/development/code-signing.md`), then `make sums`; also builds the same packages as `VERSION=$UPGRADE_FROM` (`dist-old/`, for the upgrade checks) and runs `make winget`; uploads the SDK, both package sets and the manifests as artifacts;
- `windows-test` (Windows runner): `bash tests/run_tests_windows.sh` natively in Git Bash against that SDK, then the editor smoke test and `tests/editor/test_run_command_windows.ps1` (the ▶ Run command in pwsh, powershell, cmd and Git Bash); under `CI=true` a skipped check fails;
- `linux-install`: `tests/dist/test_linux_packages.sh` in clean `ubuntu:22.04`, `debian:12` and `ubuntu:24.04` containers (each package installed over its older version, the `.deb` with the whole suite through it, then the `.tar.gz`);
- `windows-install`: `tests/dist/test_windows_setup.ps1` on Windows Server 2022 and 2025 (upgrades from the older setup — another folder, the same folder, refused with exit 3 while cstar runs — then silent install, a new terminal, the editor's CLI lookup, the signatures (`-ExpectSigner`), reinstall, uninstall, the user PATH restored, the zip); on Server 2025 also `winget validate` on the manifests;
- `release` (only on a `v*` tag, after all five pass; the only job with `contents: write`): checks `SHA256SUMS`, then `gh release create` with the five files, the winget manifests zip and notes from CHANGELOG (`tools/release/release-notes.py <version>`); a version with `-` is a pre-release; an existing release fails the job. How to release: `docs/development/building-and-testing.md` § "Making a release".

The jobs after `dist` use its artifacts. The `tests/dist/` scripts install software and edit the user PATH, so run them only on throwaway systems (CI runners, containers, VMs), never on a development PC. `.github/ci-annotate.sh` turns `FAIL` blocks into annotations. The Windows harness also runs from WSL (`make test-windows`) and natively in Git Bash on any Windows machine. Keep local commands and the workflow in sync.

**Seeing the generated C:** the driver deletes `gen.c` after linking. To keep it, put a `clang` shim first on `PATH` that copies `*/gen.c` before calling the real clang (recipe in `docs/internals/code-generation.md` § "Inspecting generated C"). Any clang warning located in `gen.c` is a bug in the generator; a warning that names a `.cst` file comes from a `cfunc`'s C body and belongs to the program.

## Architecture (pipeline)

```
src/lexer.cpp     tokens, INDENT/DEDENT, comments, literals           — stops at FIRST error
src/parser.cpp    recursive descent → AST (src/ast.h)                 — stops at FIRST error
src/modules.cpp   link_imports: resolve, reject cycles, mangle (__csm<id>_<name>),
                  flatten into entry AST; run/build prune unused imported decls,
                  `check` (strict) validates all of them; no-op with no imports
src/manifest.cpp  parse_manifest: reads and checks cstar.toml (SPEC §16); modules.cpp finds it and the packages
src/lockfile.cpp  cstar.lock and the checksum of a package (SPEC §16.6); main.cpp compares it before every compilation
src/packages.cpp  what the linker and `cstar install` share: finding the project, checking a package
src/installer.cpp `cstar install`, `cstar add` (SPEC §16.9, §16.10): version choice, checks of the files, writing; git.cpp runs `git`
src/scaffold.cpp  `cstar new` (SPEC §16.11): the first files of a program or a package
src/semantic.cpp  5 phases — reports ALL errors
src/codegen.cpp   AST → gen.c (+ native-int lane, definite assignment, alloc-free proof)
src/main.cpp      CLI, cache key (built-in SHA-256, src/sha256.cpp), runtime-object cache, clang invocations
src/manager.cpp   start/stop/restart/delete/enable/disable/list/logs (SPEC §10.1): one supervising cstar process per app, state in ~/.local/state/cstar
src/platform*     the driver's only OS layer: platform.h; platform_posix.cpp (Linux), platform_win.cpp (Windows)
runtime/          cstar_rt.{h,c}; OS calls via cs_os_* — POSIX in cstar_rt.c, Windows in cstar_rt_win.c (included last, _WIN32 only)
```

- **Semantic phases** (in order): declaration discovery (this is why forward references work), globals, top-level/`main:` statements, function bodies (locals, capture analysis/cell boxing, static arity checks), then cross-scope `variable.<q> name` resolution. The last runs after everything else so it can target functions declared later in the file.
- **Callee identity and builtin shapes are resolved at compile time.** Arity and named-argument errors are compile errors. Each builtin becomes one direct `cs_builtin_*` C call, driven by the table in `src/builtins.h`. Builtins the program doesn't use emit nothing.
- **Runtime embedding:** `tools/embed.cpp` produces `build/runtime_embed.h` from the runtime sources, a precompiled `build/cstar_rt.o` and the build host's CPU fingerprint (`build/cstar_rt.cpu`: the cpuid feature flags, computed by `src/cpu_fingerprint.cpp` both at build time and at run time). As a result, **any runtime edit rebuilds every TU** and re-keys the runtime cache. If the CPU doesn't match, the driver falls back to `$XDG_CACHE_HOME/cstar/rt-<key>.o`. Module search: importing file's folder, CWD, then `$CSTAR_PATH` (`<rel>.cst`, then `<rel>/__init__.cst`).
- **Runtime model:** `cs_value` is a 32-byte tagged union passed by value (the inline range `{start, stop, step}` is its widest member). Memory is managed by a non-moving mark & sweep GC (blocks up to 512 bytes live in 64 KiB size-class pages, larger ones on a list) whose roots are shadow-stack frames (`cs_frame_begin`), registered globals and a protect stack. Runtime errors become exception instances. Every failing operation is passed its source line, so an uncaught error prints `file:line: runtime error: …`.
- **Codegen invariants** (`docs/internals/code-generation.md` § "Rules the generator must keep"):
  - forward declarations come before all definitions;
  - every failing op gets its line number;
  - reads are guarded unless definite assignment proves them safe;
  - temporaries are cleared at statement boundaries, and every live value is rooted at every safe point;
  - `return` and `try` keep the frame and protect depths restorable;
  - integer edge cases behave as cstar specifies (wrap, signs, `MIN / -1`).
- **Optimisation lanes are conservative:** a lane bails out ("poisons") on anything it can't prove. Performance changes are validated A/B with byte-identical stdout, stderr and exit codes (`docs/performance/optimization.md` §9).

## Tests (`tests/cases/`)

| Sidecar | Meaning |
|---|---|
| `NAME.out` | **required**, exact byte match of stdout |
| `NAME.err` | each non-empty line must appear as a **substring** of stderr; if the file is absent, stderr must be empty |
| `NAME.exit` | expected exit code (default 0) |
| `NAME.in` | stdin |

- Prefixes group cases by area: `rt_` uncaught runtime errors, `err_` compile/runtime failures, `cf_`, `bi_`/`bi_py_`, `col_`, `fn_`, `cls_`/`exc_`/`gc_`, `varq_`/`xvar_`, `imp_` (fixtures in `tests/cases/lib/`), `cfn_`/`ext_`/`ptr_`/`proc_` native interop, and others. The full table is in `docs/development/building-and-testing.md`.
- To add a case, start the `.cst` with a one-line comment naming what it proves and its SPEC §. Generate the `.out` with `build/cstar run`, **review it** (cross-check against Python where parity applies), then add `.err`/`.exit` for failures.
- Every bug fix lands with a regression case. Never loosen a test to make it pass.
- The harness isolates `XDG_CACHE_HOME` and scratch dirs per run.
- The `procmem_` checks run `tests/procmem/target.c` as a second process and read and write it with `tests/procmem/peek.cst`; as root, the refused-permission check runs peek as `nobody` (`setpriv`).
- The `pm_*` checks (`tests/pm/run.sh CSTAR WORKDIR [CHECK...]`) start real background programs, each check with its own `XDG_STATE_HOME`; the harness runs them beside the cases. They wait on conditions with a deadline, never a fixed time, and fail if a process is left. `systemctl`/`loginctl` are stand-ins there, so no check changes the machine's login setup. On Windows `tests/pm/run_windows.sh` (the `pm_win_*` checks); `enable` is tested there only by `tests/dist/test_windows_setup.ps1`.
- The `pkg_*` checks (`tests/pkg/run.sh WORKDIR CHECK...`, with `CSTAR_BIN`) build small projects with `cstar.toml` files (`tests/pkg/install.py` puts packages from git in place); they run in both harnesses, `pkg_owner` only on Linux as root or with `sudo`. `tests/pkg/git_checks.sh` tests `cstar install` and `cstar add` with repositories made on the spot (needs `git`, no network); `pkg_new` uses it too.
- The `ext_`/`rt_ext_` cases call `tests/ffi/cstest.c`, which the harness builds into the git-ignored `tests/cases/lib/ffi/` before the cases. To run one of them on its own, run `bash tests/ffi/build.sh` once first. The Windows harness builds `cstest.dll` there itself, with the SDK's clang (`build.sh --dll`).

## Rules that are easy to break

- **Normative docs:** `SPEC.md`, `docs/contracts/*` and `docs/reference/cross-scope-access.md`. When the compiler disagrees with them, the compiler is wrong. Where contracts and SPEC differ, the contracts win. To change behaviour, update the contract or SPEC first, then the code.
- **SPEC section numbers never change.** Source comments, tests and the editor extension cite `SPEC §…`, so add new subsections instead of renumbering.
- **Quoted error messages are normative.** Tests match them as substrings. Change the message text in code, SPEC and `.err` files together.
- **Language changes need editor updates.** A new builtin, keyword, method or exception must also go into `editors/vscode/src/extension.js` (`BUILTIN_DOCS`, `RESERVED`, `KEYWORD_DOCS`, `METHOD_DOCS`, `EXCEPTION_DOCS`) and the grammar/snippets. The smoke test asserts on these lists (see `docs/development/editor-extension.md`).
- **Moving or renaming a doc** means updating every reference to it (`grep -rn "docs/" src runtime bench editors tests`) and rerunning `check_docs.py --links`.
- **Doc code samples are executed:** a ```` ```python ```` fence followed by a ```` ```text ```` fence is a test (stdout then stderr). Use `<!-- no-run -->` before the fence to skip one.
- **Some docs are historical records:** `docs/history/*` and `docs/performance/baseline-*.md` describe a past moment. Add a note to them instead of updating.
- **Repeated counts and versions:** test counts, "N builtins" and the version string appear in several docs and may already be stale. The real values come from `make test` and `cstar --version`.
- **Vocabulary:** write *text* (not string) and *map* (not dict). The language is **cstar** (lowercase; called Pentest before v0.3) and the CLI is `cstar`. The legacy names — the `pentest` command, `.pen`/`.pent`, `$PENTEST_PATH`, the editor's `pentest.*` settings and commands — were removed in 0.7.0 (a `.pen`/`.pent` path now gets a rename hint); mention them only as removed. Historical docs and recorded bench results (`bench/results/`, `tools/hpcbench/RESULTS.md`) keep the old names; the bench runners keep `pen` as an internal label so their output lines up with those records, and only `bench/run.sh` still uses `.pen` (scratch copies for the frozen `pentest-m1`).
- **The language deliberately differs from Python:** `//` is a comment, `and`/`or` return `bool`, an unparenthesised `a, b` joins into text, exception matching is by exact class, and `eval`/`exec` are rejected. Read `docs/guide/gotchas.md` before writing `.cst` code.
- **`build/` is git-ignored**; `make` recreates it. `examples/` and top-level `tests/*.cst` are git-ignored scratch.
- **Bench runners overwrite recorded results:** `bench/run-m2b.sh`, `run-m2c.sh` and `run-varq.sh` rewrite the baselines in `bench/results/` that `docs/performance/` quotes. Only `bench/run.sh` is insulated, because it uses the frozen `bench/tools/pentest-m1`.
- **Fixed bugs:** when you fix a bug listed in `docs/reference/known-issues.md`, delete its entry and note the fix in `CHANGELOG.md` under *Unreleased*.
