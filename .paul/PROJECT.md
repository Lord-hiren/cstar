---
description: "Write code as freely as JavaScript or Python and get speed that matches or beats C, on Windows and Linux"
type: Project
about: "cstar"
---

# cstar

## What This Is

cstar (formerly Pentest) is a Python-like language that compiles to native code through C, with speed that
matches or beats C. It is growing into a full Windows and Linux SDK with a built-in web server, AI training
with automatic GPU pickup, direct memory access, a package manager and user-defined rules.

## Core Value

Developers write code as freely as in JavaScript or Python and get speed that matches or beats C, on Windows
and Linux, with servers, packages and low-level memory access built in.

## Current State

| Attribute | Value |
|-----------|-------|
| Type | Application (programming language + toolchain) |
| Version | 0.4.0 (`cstar --version`; release commit 2c5a001, annotated tag `v0.4.0` local — published when you push the tag, CI then creates the GitHub Release). Last published release: 0.3.0, 2026-11-13 |
| Status | Working compiler on Linux and Windows. Building v0.4, Phases 5–9 done: a native `cstar.exe`, a runtime byte-identical to Linux (HTTP via WinHTTP), its own bundled clang, preview packages (a Windows setup program and zip, a Linux `.deb` and `.tar.gz`, each tested by installing, running and uninstalling), sources saved by Windows tools, and `args()`/`env()` (verified on both OSes); CI tests every push on Linux and Windows and builds and install-tests the packages on clean systems. Phase 10 done: legacy names removed, the editor works on Windows, upgrades and winget manifests, a signing pipeline, and CI that publishes a tagged release from the tested packages. v0.4 is code-complete; publishing waits on your push. v0.5 code-complete (Phases 11–14): C functions (`cfunc`, `cinclude`), `extern` libraries and `ptr`, `buffer`, and other-process memory (`proc_open`) — all of SPEC §15 (Windows CI green). v0.6 code-complete (Phases 15–19): JSON, TCP sockets, the event loop, the HTTP server API, speed work against Node.js and a process manager (Linux and Windows CI green). v0.7 closed 2026-12-27 with Phase 23 (hosted registry) deferred: packages work on Linux, from `cstar new` to publishing with git (Phases 20–22); Windows CI green in every job 2026-12-29 (run 52460550490, after a Windows fix: `cstar install` left git running). Active: Release 0.7.0 (Phases 24–25, created 2026-12-29) publishes everything since 0.3.0 as cstar 0.7.0, unsigned; 0.4.0 is not published (the tag stays as history) |
| Last Updated | 2026-12-29 |

## Requirements

### Core Features

- Cross-platform SDK: install once on Windows or Linux, no separate compiler needed
- Built-in web server for APIs (Node.js / Flask style) with JSON
- Native interop: inline C, calling C libraries (FFI), direct memory access
- Package manager for community packages (npm / pip style)
- Tensors with automatic GPU pickup, then AI training
- User-defined rules (operator overloading → decorators → templates → macros)

### Validated (Shipped)

- [x] Core language: control flow, collections, text/bytes, functions and closures, classes, exceptions, GC — 0.2.1
- [x] Cross-scope variable access (`variable.global/parent/<fn>`) — 0.2.1
- [x] Script-style code with no boilerplate (`main:` optional) — 0.2.1
- [x] Imports (`import`/`from`), HTTP client builtins, SIMD vectors (`fvec`/`ivec`) — 0.3.0
- [x] VSCode extension (highlighting, completion, hover, diagnostics, Run) — 0.2.1
- [x] Build and test from Windows through WSL; LF-only, byte-exact repository; docs that match the code — Phase 1
- [x] CI workflow for the four gates (warning-free build, tests, smoke test, docs checker) — Phase 1; green on GitHub `main` since the 0.3.0 release
- [x] Renamed to cstar everywhere: the `cstar` CLI (`index.cst` default entry, extension-less `build` output, `$CSTAR_PATH`, `~/.cache/cstar`), `.cst` sources, cstar in error messages, the VSCode extension (`cstar-lang.cstar-lang`), internal names (`cstar_rt`, `cs_`), SPEC and all docs; the legacy `pentest` / `.pen` / `.pent` / `$PENTEST_PATH` / `pentest.*` names keep working until v0.4 — Phase 2
- [x] SPEC specifies all 78 builtins, including the SIMD vectors (§5.11.9) — Phase 2
- [x] No open known issues, each fix guarded by a test that fails on the old build: text built with `s += x` in functions is amortized (#9); `format()` matches Python on its whole subset — zero-padded regrouping, sign placement, fills, code points (#7 and its cluster); a run without a cache leaves nothing in `$TMPDIR` (#8); `fvec %` raises the scalar `TypeError` (#10) — Phase 3
- [x] Released as **cstar 0.3.0**: version string, SPEC and docs describe it as released, CHANGELOG `[0.3.0] — 2026-11-13`, annotated tag `v0.3.0`, GitHub `main` fast-forwarded to the release with its first green CI run — Phase 4
- [x] **Milestone v0.3 cstar Foundation** — complete 2026-11-17 (4 phases, 11 plans; see `.paul/MILESTONES.md`)
- [x] The driver's OS access sits behind one platform layer (`src/platform.h`; `platform_posix.cpp`, `platform_win.cpp`); the run cache needs no `sha256sum` (built-in SHA-256); the runtime object is matched by a cpuid fingerprint (no `/proc/cpuinfo`) — Phase 5
- [x] A native Windows `cstar.exe`, cross-built from WSL with llvm-mingw (`make windows`): `--version`, `--help`, usage errors and `check` identical to Linux (0 unexplained differences over 374 files, 0 CR bytes); Windows path, cache and output rules in SPEC §10 — Phase 5
- [x] The runtime runs on Windows: `runtime/cstar_rt_win.c` behind `cs_os_*` (binary std streams, UTF-8 console, clocks, UTF-8 `open()` paths, 64-bit offsets); every test program gives byte-identical output through `cstar.exe run` (`make test-windows`); cstar's own nan/inf spelling and CRLF-tolerant `input()` on every OS — Phase 6
- [x] HTTP builtins on Windows via WinHTTP (nothing shipped), byte-identical requests and responses to libcurl on Linux, proven by the shared `http_local` check; a Linux `http_post(url, None)` stdin leak fixed — Phase 6
- [x] A self-contained Windows SDK folder (`make sdk`): `cstar.exe` uses the llvm-mingw clang bundled next to it (trimmed: 300 MB, 74 MB zipped), so nothing is needed on `PATH`; first program 1.5 s, then 0.16 s; the whole Windows suite runs on it — Phase 7
- [x] Source files the way Windows tools save them: a leading UTF-8 BOM is ignored, UTF-16/UTF-32 files get `source file is UTF-16; save it as UTF-8` (SPEC §3.1) — Phase 8
- [x] Programs read their arguments with `args()` and environment variables with `env(name[, default])` (SPEC §5.11.10); both are *shadowable* builtins — a user binding named `args`/`env` wins, so `*args` keeps working (§3.5); 80 builtins, 78 reserved. Linux verified; the Windows UTF-16 argv/env code awaits its first `make test-windows` — Phase 8
- [x] CI on every push: the Linux gates; the Windows suite on a Windows runner (the harness also runs natively in Git Bash); one `make dist` building all five packages (Linux driver from an `ubuntu:22.04` container, glibc 2.34); install tests of the `.deb`/`.tar.gz` on Ubuntu 22.04/24.04 and Debian 12 (the whole suite through the installed driver) and of the setup on Windows Server 2022/2025 — Phase 9
- [x] Legacy Pentest names removed (`pentest`, `.pen`/`.pent` with a rename hint, `$PENTEST_PATH`, editor `pentest.*`) — Phase 10
- [x] The VS Code extension on Windows: finds the installed cstar by itself; ▶ Run works in PowerShell, cmd and Git Bash — Phase 10 (real-VS-Code check on Windows pending)
- [x] Release-grade installers: upgrades tested on both OSes, the setup refuses while cstar runs, winget manifests (`cstar.cstar`) — Phase 10
- [x] Code signing pipeline: two rounds (exes, then the setup) through SignPath Foundation once configured; test-signed branches; unsigned releases until then — Phase 10
- [x] C functions: `cfunc name(p: ctype, …) -> ctype:` with a C body and `cinclude` (system and local headers): every §15.2 number type, bool, None, text and bytes; `cstar_raise` from C; errors at the cstar call line; C diagnostics at `.cst` lines; local headers in the run-cache key — Phase 12 (Linux; Windows runs pending)
- [x] `extern "lib", …:` blocks call shared-library functions through typed C pointers (no libffi): lazy load at the first call, retried after a failure; OS suffixes filter names and paths; relative paths resolved from the `.cst` folder and part of the run-cache key; Windows searches the program's folder and System32 only; the opaque `ptr` type — Phase 13 (Linux verified; the Windows harness checks are written, their CI run pending your push)
- [x] Raw memory and other processes: `buffer(n)`/`buffer_from(x)` with typed little/big-endian access, passed to C with no copy; `proc_open(pid)` reads and writes another process's memory all or nothing (Linux ptrace access rules, Windows OpenProcess), handles closed by the collector; 83 builtins — SPEC §15 complete — Phase 14 (Linux verified; Windows checks written, CI run pending your push)
- [x] JSON in and out: `json_text(value[, indent])` writes JSON byte for byte as Python's `json.dumps`, and `json_parse(source)` reads JSON text or UTF-8 bytes as Python's `json.loads`, with its error messages and positions; both shadowable; 85 builtins (SPEC §5.11.11) — Phase 15 (Linux verified, 0 differences against Python over 780 000 generated cases; Windows green in CI run 52063039468)
- [x] TCP sockets: `tcp_connect(host, port[, timeout])` → `socket` (send/recv/shutdown/set_timeout/close) and `tcp_listen(host, port[, backlog])` → `listener` (accept), blocking with optional timeouts, IPv4/IPv6 and DNS, the same OSError texts on Linux and Windows; 87 builtins (SPEC §5.11.12) — Phase 16 (Linux verified; Windows ran in CI 484/485, then green with the send-timeout fix in CI run 52063039468)
- [x] Event loop: Node-style callbacks — `l.on_accept`, `s.on_data`/`on_error`, a never-waiting `s.write` with `end()`/`pending`, `after`/`every` timers, `run_loop`/`stop_loop`; epoll on Linux, WSAPoll on Windows, nothing shipped; a failing wait raises instead of spinning; 91 builtins (SPEC §5.11.13) — Phase 17 (Linux verified incl. 50 concurrent Python clients; Windows green in CI run 52063039468)
- [x] HTTP server: `app = http_app()`, `app.route(method, pattern, fn)` with `<name>`/`<path:name>` parameters, Flask-style return values (text, map/list → JSON, bytes, None → 204, `(body, status[, headers])`), `app.listen`, HTTP/1.1 keep-alive and pipelining with automatic 404/405/400/413/431/500/501; `app.static(prefix, folder)` serves files with Content-Type, index.html, 301, Last-Modified/304 and no escape from the folder; 92 builtins (SPEC §5.11.14) — Phase 18 (Linux verified; Windows green in CI run 52063039468)
- [x] Speed against Node.js, measured (docs/performance/vs-node.md): the HTTP server serves 1.44–1.98× its requests; size-class GC pages, 128-byte instances, method site caches and an object number lane bring records to 1.29× / 1.50× (kernel / wall), wordfreq to 0.91× / 1.05×, particles to 0.90× / 1.24×; ptrlist stays behind at 0.85× / 0.78× — Phase 19
- [x] Process manager: `cstar start/stop/restart/delete/list/logs` keeps programs running without a terminal, restarts them after a crash and keeps their logs; `cstar enable/disable` starts them with the computer (systemd user unit, Windows Run key at logon) (SPEC §10.1) — Phase 19 (Linux and Windows green in CI run 52063039468)
- [x] Packages, first half: `cstar.toml` names packages in local folders and from git, `import` finds them by name, `cstar.lock` pins commit and checksum, and changed files are refused (SPEC §16) — Phase 20 (Linux; Windows not run)
- [x] Packages, second half: `cstar add <git-url>` finds the newest version, writes it into `cstar.toml` and installs it, and updates packages; `cstar install` downloads with git, takes the lowest versions that satisfy everyone and records them in `cstar.lock`; nothing in a package is run (SPEC §16.9, §16.10) — Phase 21 (Linux; Windows not run)
- [x] `cstar new hello` makes a program and `cstar new --package ports` a package with a test, both ready to run, and nothing is overwritten (SPEC §16.11); docs/guide/publishing.md leads from there to a version that others get with `cstar add`, and check_docs.py runs its commands — Phase 22 (Linux; Windows not run)
- [x] An uncaught error in an imported file or package names that file by its full path, with its own line, at no cost while a program runs (SPEC §9.3; known issue 13) — Phase 22 (Linux; Windows not run)
- [x] Release pipeline: a `v*` tag makes CI rebuild, test and publish the GitHub Release from the same files; INSTALL.md; cstar 0.4.0 committed and tagged — Phase 10 (publishing pending your push)
- [x] Installable preview packages (`make dist`, version `0.4.0-preview.1`): a per-user Windows setup program (no admin, adds cstar to PATH without disturbing it, clean uninstall) and zip; a Linux `.deb` (Ubuntu 22.04+ / Debian 12+, pulls clang and libcurl) and `.tar.gz` with `install.sh`; the Linux driver needs only glibc 2.34 — Phase 7
- [x] **Milestone v0.7 Package Manager** — closed 2026-12-27 (3 phases, 6 plans; Phase 23 deferred; not released; Windows CI not green yet; see `.paul/MILESTONES.md`)

### Active (In Progress)

- [ ] **v0.5 Native Interop** (phases 11–14, started 2026-12-15): C functions (`cfunc`), typed `extern` calls into shared libraries, a `buffer` type and other-process memory. Phase 11 done 2026-12-16: SPEC §15 approved, every mechanism prototyped (Linux runs, Windows builds). Phase 12 done 2026-12-18: C functions (SPEC §15.3 complete). Phase 13 done 2026-12-19: `extern` blocks and `ptr` (SPEC §15.4). Phase 14 done 2026-12-19: `buffer` and process memory (SPEC §15.5–§15.6). Code-complete; the Windows CI run of Phases 11–14 and the milestone close wait on a push
- [ ] **v0.4 Cross-platform SDK** (phases 5–10, started 2026-11-17): a native Windows SDK anyone can install — one installer (`.msi` / winget), a bundled C compiler, no WSL; Linux keeps working and gets a tarball / `.deb`; the same tests pass natively on both in CI

### Planned (Next)

- [ ] **v0.6 Built-in Server & JSON** (phases 15–19, started 2026-12-20): Phase 15 done 2026-12-20 (JSON: `json_text`, `json_parse`); Phase 16 done 2026-12-21 (TCP sockets); Phase 17 done 2026-12-21 (event loop); Phase 18 done 2026-12-22 (HTTP server API, static files); Phase 19 done 2026-12-27 (speed vs Node.js, the process manager with start at boot). Code-complete, Linux and Windows green; the milestone close is next
- [ ] Hosted registry, package signatures and `cstar publish` (Phase 23) — deferred 2026-12-27, unscheduled
- [ ] **Release 0.7.0** (phases 24–25, started 2026-12-29): release readiness (version 0.7.0, CHANGELOG, docs, a warning-free tag build), then publish from CI on the `v0.7.0` tag and check the published packages
- [ ] v0.8 Tensors & Auto-GPU (phases 26–30)
- [ ] v0.9 AI Training (phases 31–34)
- [ ] v0.10 User-defined Rules (phases 35–38)

### Out of Scope

- `eval` / `exec` / `compile` — by design: programs are compiled ahead of time, no interpreter ships
- macOS — not part of the current vision; revisit after v0.4

## Target Users

**Primary:** developers who want scripting-language ease with native speed
- Security engineers writing scanners, parsers and network tools (the project's origin)
- API/backend builders (v0.6+) and AI developers (v0.8+)

**Secondary:** package authors in the cstar community (v0.7+)

## Constraints

### Technical Constraints

- `SPEC.md`, `docs/contracts/*` and `docs/reference/cross-scope-access.md` are normative; SPEC section numbers never change; quoted error messages are normative
- Optimisations must keep output byte-identical (stdout, stderr, exit code)
- Programs stay single-file native binaries; heavy optional libraries (GPU, ONNX) are loaded at runtime, never required
- Runtime depends on libc + libm + libcurl on Linux, and on Windows' own UCRT + WinHTTP on Windows (nothing shipped)
- Programs build and run on Linux x86_64 and Windows x86-64; the Windows SDK bundles its clang (llvm-mingw, trimmed), and a `cstar.exe` outside the SDK uses `clang` on `PATH`. `cstar.exe`, the SDK and every package are cross-built in WSL from `/root/toolchains`. This Windows development machine builds and tests everything through WSL (Ubuntu 24.04); nothing is installed on Windows itself except, with your consent, a test install of the setup program that is removed again
- `make test` needs `python3` (the `http_local` check's local server)
- The Linux packages carry a driver built on Ubuntu 22.04 (`tools/dist/linux/build-portable.sh`: root, `debootstrap`), so they need only glibc 2.34; `make dist` needs `nsis` in WSL
- Packages carry no personal name or e-mail: Publisher/Maintainer is "cstar project" with the repository URL

### Business Constraints

- To be defined during /paul:plan

## Key Decisions

| Decision | Rationale | Date | Status |
|----------|-----------|------|--------|
| Rename the project to cstar | Project vision: the fastest and easiest language | 2026-11-04 | Active |
| Process manager = one supervising cstar process per app, no central daemon; an app runs only while its supervisor holds a file lock; the environment is never stored | A crash affects one app; pids and status files can go stale, a lock cannot | 2026-12-24 | Active |
| Start at boot is opt-in per app; one login entry starts every enabled app with its saved program, without compiling | No root or administrator rights; a source edit never takes effect by surprise | 2026-12-25 | Active |
| Instance attribute names live in program-wide shapes that are never freed (limit 4096); `cs_value` stays 32 bytes | Sites compare shape pointers; instances shrink from 256 to 128 bytes | 2026-12-23 | Active |
| HTTP server = an app object with Flask-style returns; static files as one method `app.static(prefix, folder)` (no Range/ETag, files read whole) | A few lines per API like Flask/Node; one method keeps the builtin count at 92 | 2026-12-21 | Active (Phase 18; Windows green) |
| Winsock send calls capped at 64 KiB; Windows' ~2 s refused connect documented, not worked around | Winsock accepts a whole non-blocking send under SO_SNDBUF, so timeouts never fired; Python behaves the same on refusal | 2026-12-21 | Active (Windows green) |
| Milestone order: rename → SDK → interop → server → packages → GPU → training → rules | Each milestone unlocks the next; the rename is cheapest now | 2026-11-04 | Active |
| GPU/AI libraries are loaded at runtime, never linked | The same binary must run on machines without a GPU | 2026-11-04 | Proposed |
| Auto-GPU for plain loops only when results are exact; tensor/AI code always uses GPU floats | Keeps the byte-identical output promise for normal code | 2026-11-04 | Proposed |
| Server uses a single-threaded event loop (Node style) | Matches the single-threaded GC | 2026-11-04 | Active (Phase 17: callbacks on epoll/WSAPoll, SPEC §5.11.13) |
| Packages come from git first, a hosted registry later | No server cost or registry attack surface at the start | 2026-11-04 | Active (Phases 20–22; the registry deferred 2026-12-27) |
| AI: cstar's own API on top of an existing C engine (e.g. ggml) | Writing kernels for every GPU vendor would take years; confirm in research | 2026-11-04 | Proposed |
| Build the Windows checkout from WSL (`wsl -d Ubuntu-24.04 -- …`) | Keeps the Windows editor workflow; the toolchain is Linux-only until v0.4 | 2026-11-04 | Active |
| LF line endings everywhere; test expectations stored byte-exact (`-text`) | CRLF broke the harness; autocrlf had silently corrupted a test file | 2026-11-04 | Active |
| `examples/` stays private; docs use inline programs | Your choice: examples are local scratch | 2026-11-04 | Active |
| One branch per phase, a commit per task; push only with your approval | The repo is public; main changes only on request | 2026-11-04 | Active |
| Source extension `.cst`; `index.cst` is the default entry; `build` writes the source name without an extension | Short, distinct names; no more `.pentest` files | 2026-11-05 | Active |
| Legacy names (`pentest` command, `.pen`/`.pent`, `$PENTEST_PATH`, editor `pentest.*` settings) keep working until v0.4 | The rename never breaks existing scripts or editor setups | 2026-11-05 | Active |
| Internal names renamed too (`cstar_rt`, `cs_`/`CS_`, `namespace cstar`, `__csm`); historical docs keep the old names with a note | One name for contributors; proven a pure rename by A/B | 2026-11-05 | Active |
| Editor extension `cstar-lang.cstar-lang`, one language id for `.cst`/`.pen`/`.pent` | Existing editor setups keep working | 2026-11-05 | Active |
| When writing the SPEC exposes a bug, SPEC states the intended rule and the bug becomes a known issue (e.g. #10, `fvec %`) | Normative docs lead the code | 2026-11-05 | Active |
| Human-verify checkpoints are automated by Claude where possible (e.g. a real VS Code test instance) | Your preference: evidence over manual steps | 2026-11-05 | Active |
| No `Co-Authored-By` trailer in commit messages (removed from history) | Your request | 2026-11-06 | Active |
| Performance fixes widen the compiler's proofs before adding runtime machinery (#9: non-retaining and terminal reads) | Outputs stay provably identical; no ABI change | 2026-11-06 | Active |
| Parity bugs are measured with a differential against the reference (Python) before fixing; `format()` is a port of CPython's layout | #7 was one symptom of seven defects; the oracle also generates the regression output | 2026-11-11 | Active |
| A value that is neither a number nor text formats as its display text (bool, None, collections); remaining format differences live in SPEC §5.11.5 item 16 | bool is its own type in cstar; one rule instead of special cases | 2026-11-11 | Active |
| A run without a cache unlinks its binary and `fexecve`s it — the driver is still replaced by the program | No files left behind, exact signals and exit codes; Windows (v0.4) needs its own approach | 2026-11-11 | Active |
| A release is a gated commit (all four CI gates, locally and in a fresh clone) plus an annotated tag; publishing is a separate decision, fast-forward only, never force | The repo is public; you decide what leaves this machine | 2026-11-13 | Active |
| Version sweeps classify mentions: current-version statements change, historical feature tags (`(0.2.1)`) stay | Rewriting them would falsify when features shipped | 2026-11-13 | Active |
| The driver's OS access goes through `src/platform.h` (one implementation file per OS); the run-cache key uses a built-in SHA-256 | The Windows port adds one file; one install requirement fewer | 2026-11-17 | Active |
| Windows toolchain: llvm-mingw (clang + lld + MinGW-w64, UCRT); cstar.exe is cross-built from WSL | Same clang as Linux, compiles the runtime's vector extensions, redistributable; MSVC can't compile the runtime and isn't redistributable | 2026-11-17 | Active |
| Windows output is byte-identical to Linux: binary std streams (`\n`, never `\r\n`), UTF-8 arguments and console, Win32 errors mapped to errno messages; the program runs as a child and `run_program` hands back its exit code | Every message and test expectation stays one byte-exact text on both OSes | 2026-11-17 | Active |
| On Windows `clang` is looked up in the `PATH` entries only (never the current folder) | `CreateProcess`'s own search would run a planted `clang.exe` from the working folder | 2026-11-17 | Active |
| The runtime's OS calls go through `cs_os_*`: POSIX in `cstar_rt.c`, Windows in `cstar_rt_win.c` (included last, so `<windows.h>` reaches nothing else); values the SPEC spells (nan/inf) are spelled by cstar, never the C library | One runtime source for both OSes; output identical by construction | 2026-11-18 | Active |
| HTTP builtins on Windows use WinHTTP; Linux keeps libcurl | Built into Windows: nothing to ship or patch, Windows certificate store and proxy; the same request/response bytes as Linux (proven by a shared test); only connection-error texts differ | 2026-11-18 | Active |
| Bundle llvm-mingw's clang (trimmed to x86-64 C) in the Windows SDK; the driver uses `<exe dir>/../toolchain/bin/clang` before `PATH` (SPEC §10); no zig/TinyCC comparison (your choice, for installers sooner) | The compiler `cstar.exe` is already built and tested with; keeps `-O3 -march=native`; redistributable | 2026-11-26 | Active |
| Preview packages: version `0.4.0-preview.1`; an NSIS per-user setup with a C PATH helper; a zip; a `.deb` and a `.tar.gz` | Shareable files now; NSIS builds in WSL; PATH must keep its `REG_EXPAND_SZ` type and length (NSIS strings stop at 1024, PowerShell writes `REG_SZ`) | 2026-11-26 | Active |
| Linux release drivers are built on the oldest supported base (Ubuntu 22.04) and the packages state the glibc read from the binary | Built on 24.04 even a static libstdc++ needs glibc 2.38; built on 22.04 it needs 2.34 | 2026-12-07 | Active |
| `args()`/`env()` are shadowable builtins, not reserved; an imported module's own calls are marked by the linker so the entry's names can't capture them | `*args` is the documented idiom; §14.3 per-module names | 2026-12-08 | Active |
| Tools that edit user state refuse malformed input before touching anything | A mangled test command line once reached the real PATH through `pathedit` (restored at once) | 2026-12-07 | Active |
| CI builds the release packages once (`dist`) and every test job uses those same bytes; install tests run only on throwaway systems (runners, containers) | What ships is what was tested; the tests edit PATH and install software | 2026-12-12 | Active |
| Legacy Pentest names removed in 0.4 (a `.pen`/`.pent` path gets a rename hint) | The promise was "until v0.4"; one name | 2026-12-14 | Active |
| Code signing through SignPath Foundation; branches test-signed; a tag without the secret is published unsigned | Free for OSS; a test signature would look untrusted in Windows | 2026-12-15 | Active |
| A release is published only by CI's `release` job on a `v*` tag, after all test jobs pass on that tag; the tag must equal `make print-version` | Published bytes = tested bytes; no mislabelled release | 2026-12-15 | Active |
| Native interop = C-bodied functions + typed `extern` declarations (typed C pointers, dlopen/LoadLibraryExW, no libffi) + `buffer` + other-process memory; no new reserved words | One conversion boundary with exact GC rules; full C speed (a typed-pointer call costs the same as a direct call); compile-time arity and type errors | 2026-12-15 | Active |
| SPEC §15 approved as drafted: lazy library loading with OSError at the call; Windows searches only the program folder + System32; little-endian buffers; no `ptr` arithmetic; callbacks, structs, variadic functions and threads out of 0.5 | Native code never reaches a GC safe point; undefined behaviour only through C or a wrong declaration | 2026-12-16 | Active |
| A cfunc is a FuncDecl with a C body; the call line reaches its wrapper through the runtime global `cs_native_line`; cfuncs are excluded from every analysis that reads cstar bodies | No ABI change; an empty cstar body is not "no effects" (try elision once missed cfunc errors) | 2026-12-16 | Active |
| Long text copies for C are protected GC blocks; a `cstar_raise` longjmp is cleaned up by the handler's protect-depth restore | Closes Phase 11's leak gap with no new unwind machinery | 2026-12-16 | Active |
| Local headers key the run cache (recursively), and only programs that have one get the extra key material | No stale cached programs; every other cache key unchanged | 2026-12-18 | Active |
| Process memory writes are all or nothing by reading the range first and writing it back if the OS stops part-way; Linux holds no handle (the `/proc/<pid>/mem` open is only the access check) | Both OSes keep partial writes; nothing to leak on Linux | 2026-12-19 | Active |
| Externs call through typed slots bound at first call, arguments checked before the library loads; the run-cache key covers the source path and resolved library paths | No libffi; an argument error never depends on the library; no stale cached program after a move | 2026-12-18 | Active |
| On Windows a resolved library path uses `\` only; one test expectation per case for both OSes (the case finds its OS and compares exact per-OS texts) | Byte-identical outputs without loosening tests | 2026-12-19 | Active |
| JSON = two flat shadowable builtins, `json_text`/`json_parse`, matching Python 3.12's json.dumps/json.loads byte for byte (values, errors, positions) except SPEC §5.11.11's listed deviations; proven by a Python differential | Server code and clients see exactly what a Python service would produce | 2026-12-20 | Active |
| JSON floats use their own Python-repr writer; cstar's print display is unchanged (deferred decision) | Python parity for JSON without changing existing output | 2026-12-20 | Active |
| Package versions: the lowest that satisfies everyone, one per program, fixed by commit and checksum in `cstar.lock`; compiling never uses the network; installing runs nothing from a package | Everyone who has a project compiles the same code; no install scripts to attack | 2026-12-27 | Active (Phases 20–21) |
| cstar never writes a file into a project through a link, and a package never takes the name of one that is used from another URL | A cloned project or a package can be hostile; both were real holes, found before the code was pushed | 2026-12-27 | Active (Phase 21) |
| Publishing a package is git only: one tag for each version, tried with a `file://` URL before the push, and a pushed tag never moves; no `cstar publish` before there is a registry | The trial finds the same mistakes; what such a command does depends on the registry | 2026-12-27 | Active (Phase 22) |
| One number stands for file and line: the lines of all source files are counted in one row, and the runtime finds the file only when it prints an error; an imported file is named by its full path (your choice) | No change to any runtime call and no cost while a program runs; the same path as in compile errors | 2026-12-27 | Active (Phase 22) |
| A guide with commands is run as a test (`console` blocks in check_docs.py, a local repository in place of GitHub) | A wrong line in a publishing guide costs every user of a package | 2026-12-27 | Active (Phase 22) |

## Success Metrics

| Metric | Target | Current | Status |
|--------|--------|---------|--------|
| Test suite | 100% green on Linux and Windows | Linux 403/403 (387 cases + 16 checks), editor 1384/1384, docs 336 links + 55 samples (2026-12-08; earlier: 384/384 in a fresh clone, 2026-12-07). Windows: 387/387 cases + 8/8 end-to-end incl. `argenv_utf8` and HTTP (`make test-windows`, 2026-12-08). The `.deb` on a clean Ubuntu 22.04 with clang 14: 369/369. CI (run 48931696352, 2026-12-12): Windows 387/387 + 8/8; the installed `.deb` 403/403 on Ubuntu 22.04, Debian 12 and Ubuntu 24.04; the setup 9/9 on Windows Server 2022 and 2025 | On track |
| Open known issues | 0 | 0 (#7–#15 closed) | Met |
| Loop/printing speed vs C (`-O3 -march=native`) | ≥ 1.0× | 0.96×–1.84× (hpcbench, 2026-10-18) | On track |
| Object-heavy speed vs C (`ptrlist`) | ≥ 0.8× (proposed) | 0.35× | At risk |
| Install → first program | One installer, no separate compiler | Windows: the setup, then `cstar run hello.cst` in a new terminal (first program 1.6 s), nothing else installed; Linux: `apt install ./cstar_0.4.0_amd64.deb` brings clang along. 0.4.0 unsigned (SmartScreen warns) until SignPath | Met (0.4.0 built; publish pending) |
| Server throughput vs Node.js | ≥ Node.js (proposed) | 1.44–1.98× (Phase 19, docs/performance/vs-node.md) | Met |

## Tech Stack / Tools

| Layer | Technology | Notes |
|-------|------------|-------|
| Compiler | C++17 (`src/`), built with clang++ | lexer → parser → modules → semantic → codegen |
| Backend | One C11 file compiled by `clang -O3 -march=native` | No IR; speed decisions made where C is emitted |
| Runtime | C11 (`runtime/cstar_rt.{h,c}`, `cstar_rt_win.c`) | Embedded in the compiler; libc + libm + libcurl on Linux, UCRT + WinHTTP on Windows |
| Memory | Non-moving mark & sweep GC | Shadow-stack roots |
| Editor | VSCode extension (JavaScript) | `editors/vscode/` |
| Tests | Bash harness, Node smoke test, Python docs checker | `make test` is the gate |

## Links

| Resource | URL |
|----------|-----|
| Repository | https://github.com/Lord-hiren/cstar |
| Documentation | docs/README.md |

---
*PROJECT.md — Updated when requirements or context change*
*Last updated: 2026-12-27 after v0.7 Package Manager*
