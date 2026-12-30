---
description: "cstar — completed milestone log"
type: Milestones
about: "cstar"
---

# Milestones

Completed milestone log for this project.

| Milestone | Completed | Duration | Stats |
|-----------|-----------|----------|-------|
| v0.3 cstar Foundation (0.3.0) | 2026-11-17 | 9 days to the release (2026-11-04 → 2026-11-13), closed 2026-11-17 | 4 phases, 11 plans |
| v0.4 Cross-platform SDK | 2026-12-30 | 28 days of work (2026-11-17 → 2026-12-15), closed 2026-12-30 | 6 phases, 15 plans; 0.4.0 tagged, never published; ships in Release 0.7.0 |
| v0.5 Native Interop | 2026-12-30 | 4 days of work (2026-12-15 → 2026-12-19), closed 2026-12-30 | 4 phases, 7 plans; ships in Release 0.7.0 |
| v0.6 Built-in Server & JSON | 2026-12-30 | 7 days of work (2026-12-20 → 2026-12-27), closed 2026-12-30 | 5 phases, 14 plans; ships in Release 0.7.0 |
| v0.7 Package Manager | 2026-12-27 | 1 day (2026-12-27) | 3 phases, 6 plans; Phase 23 deferred; Windows CI green 2026-12-29 (run 52460550490); ships in Release 0.7.0 |

---

## ✅ v0.3 cstar Foundation

**Completed:** 2026-11-17 (released as cstar 0.3.0 on 2026-11-13, tag `v0.3.0`)
**Duration:** 9 days of work, 2026-11-04 → 2026-11-13; closed out 2026-11-17

### Stats

| Metric | Value |
|--------|-------|
| Phases | 4 (dev environment, rename, known issues, release) |
| Plans | 11 (3 + 5 + 2 + 1) |
| Commits | 48 since `main` @ `6c82d72` (46 up to the release commit `d31f120`) |
| Key files (from plan summaries) | 60 |
| Repository diff to the release | 522 files, +14,946 / −53,368 (most of the deletions are build output that stopped being tracked) |
| Test suite | 372 checks (365 cases + 7) → **381** (368 cases + 13); smoke 1294 → **1363**; docs 310 links + 53 samples |
| Known issues | 4 open → **0** |

### Key Accomplishments

- **A working development loop on this machine.** cstar builds and tests from Windows through WSL. The repository is
  LF-only and byte-exact, build output is no longer tracked, and a CI workflow runs four gates: warning-free build,
  tests, editor smoke test, docs checker. CI is green on GitHub `main`.
- **Pentest became cstar everywhere**: the `cstar` CLI, `.cst` sources, `index.cst` as the default entry,
  extension-less `build` output, `$CSTAR_PATH`, the cache folder, error messages, the VS Code extension
  (`cstar-lang.cstar-lang`), internal names (`cstar_rt`, `cs_`), SPEC and every doc.
  - An A/B comparison proved it a pure rename: identical outputs and identical generated C apart from names.
  - The legacy names keep working until v0.4.
- **The SPEC caught up with the code.** §5.11.9 specifies the SIMD vectors, all 78 builtins are counted, and every
  remaining `format` deviation from Python is listed (§5.11.5 item 16).
- **Text building is linear.** `s += x` inside a function grows in place: 400,000 appends went from 4.9 s to
  0.011 s, with 366/366 outputs byte-identical.
- **`format()` matches Python.** A 5,705-pair differential found #7 to be one of seven defects in the same padding
  step. One CPython port fixed them all, so code points count and a precision cut can no longer produce invalid
  UTF-8.
- **No open known issues.**
  - A run without a cache leaves nothing in `$TMPDIR` (`fexecve`, same process model).
  - `fvec %` raises the scalar `TypeError`.
  - Every fix has a regression test shown to fail on the old build.
- **cstar 0.3.0 released.** The version string, SPEC and docs describe it as released, and the CHANGELOG has its
  `[0.3.0]` section. The annotated tag `v0.3.0` points at the gated release commit. GitHub `main` was fast-forwarded
  to it, and its first CI run passed.
- **The editor extension was checked in a real VS Code** (45 end-to-end checks), not only by the smoke test.

### Key Decisions

| Decision | Date |
|----------|------|
| Rename to cstar; milestone order rename → SDK → interop → server → packages → GPU → training → rules | 2026-11-04 |
| Build from WSL; LF everywhere; byte-exact test expectations; one branch per phase, push only with your approval | 2026-11-04 |
| `.cst`, `index.cst`, extension-less build output; legacy names until v0.4; internal names renamed too | 2026-11-05 |
| When writing the SPEC exposes a bug, SPEC states the rule and the bug becomes a known issue | 2026-11-05 |
| Human-verify checkpoints are automated where possible | 2026-11-05 |
| No `Co-Authored-By` trailer in commits (history rewritten) | 2026-11-06 |
| Performance fixes widen compiler proofs before adding runtime machinery | 2026-11-06 |
| Parity bugs are measured with a differential against the reference implementation first | 2026-11-11 |
| Values that are neither numbers nor text format as their display text (bool, None, collections) | 2026-11-11 |
| A cache-less run unlinks its binary and `fexecve`s it | 2026-11-11 |
| A release is a gated commit + annotated tag; publishing is a separate decision, fast-forward only | 2026-11-13 |
| Version sweeps keep historical feature tags such as `(0.2.1)` | 2026-11-13 |

### Carried Forward

- D-10: keep the real-VS-Code end-to-end test in the repo as a local-only check (optional).
- D-11: the benchmark tooling still uses `.pen` / `build/pentest`; fix before the v0.4 legacy removal.
- D-12: the membership `TypeError` still names the retired `->` operator.
- D-13: format error parity, documented in SPEC §5.11.5 item 16.
- The GitHub Release page for `v0.3.0`, which you create (notes prepared).

Archive: [milestones/v0.3.0-ROADMAP.md](milestones/v0.3.0-ROADMAP.md)

---

## ✅ v0.4 Cross-platform SDK

**Completed:** 2026-12-15 (code-complete with Phase 10); closed 2026-12-30
**Duration:** 28 days of work, 2026-11-17 → 2026-12-15
**Not released on its own:**
- cstar 0.4.0 was committed (`2c5a001`, 2026-12-15) and tagged `v0.4.0`.
- The tag points at `96bd795` (2026-12-19), which adds the v0.5 interop work, and it is on GitHub.
- Its CI run 50581168193 failed in the linux Build on a compiler warning, so the release job never ran.
- On 2026-12-29 you decided not to publish 0.4.0. The tag stays as history, and everything ships in cstar 0.7.0
  (Release 0.7.0).

### Stats

| Metric | Value |
|--------|-------|
| Phases | 6 (platform layer, portable runtime, bundled compiler and preview installers, arguments and environment, cross-platform CI, installers and release) |
| Plans | 15 (2 + 2 + 2 + 2 + 2 + 5) |
| Commits | 90 since the v0.3 close `65d3f7d`, up to `22319e2` (88 up to the release commit `2c5a001`) |
| Repository diff | 243 files, +17,121 / −1,292 |
| Test suite (Linux) | 381 checks (368 cases + 13) → **403** (387 + 16); smoke 1363 → **1419**; docs 356 links + 55 samples |
| Builtins | 78 → **80** (`args`, `env`) |
| Known issues | 0 open → **0** |

### Key Accomplishments

- **A native Windows `cstar.exe`**, cross-built from WSL with llvm-mingw.
  - The driver's OS access sits behind one platform layer, the run cache uses a built-in SHA-256, and the runtime
    object is matched by a cpuid fingerprint.
  - `--version`, usage errors and `check` are identical to Linux.
- **The runtime on Windows, byte-identical to Linux.**
  - Binary std streams, a UTF-8 console and UTF-8 paths.
  - cstar's own nan/inf spelling and a CRLF-tolerant `input()`.
  - HTTP through WinHTTP, so nothing extra ships; `http_local` proves the same bytes as libcurl.
- **A self-contained SDK.** `cstar.exe` uses the trimmed llvm-mingw clang bundled next to it (300 MB, 74 MB
  zipped). The first program takes 1.5 s, later ones 0.16 s.
- **Packages you can install.**
  - Windows: a per-user NSIS setup (no admin; PATH kept byte for byte; clean uninstall and upgrades; refuses while
    cstar runs) and a zip.
  - Linux: a `.deb` and a `.tar.gz` whose driver needs only glibc 2.34.
  - winget manifests.
- **Programs read `args()` and `env()`**, and source files work the way Windows tools save them: a BOM is ignored,
  and a UTF-16/UTF-32 file gets an error that explains it.
- **CI on every push.**
  - The Linux gates and the Windows suite on a Windows runner.
  - One `make dist`.
  - Install tests on Ubuntu 22.04/24.04, Debian 12 and Windows Server 2022/2025.
  - All 8 jobs were green in run 48931696352.
- **The legacy Pentest names are gone.** The editor finds cstar by itself, and ▶ Run works in PowerShell, cmd and
  Git Bash.
- **Signing and release pipelines.** Signing goes through SignPath once it is set up (branches are test-signed). A
  `v*` tag makes CI publish the files it tested.

### Key Decisions

| Decision | Date |
|----------|------|
| The driver's OS access goes through `src/platform.h`; a built-in SHA-256 for the run cache | 2026-11-17 |
| Windows toolchain = llvm-mingw, `cstar.exe` cross-built from WSL; Windows output byte-identical to Linux; `clang` looked up in `PATH` entries only | 2026-11-17 |
| The runtime's OS calls go through `cs_os_*`; HTTP on Windows uses WinHTTP | 2026-11-18 |
| The SDK bundles llvm-mingw's clang, trimmed; NSIS per-user setup with a C PATH helper | 2026-11-26 |
| Linux release drivers are built on Ubuntu 22.04 (glibc 2.34); tools that edit user state refuse malformed input first | 2026-12-07 |
| `args()`/`env()` are shadowable builtins | 2026-12-08 |
| CI builds the packages once and every test job uses those bytes; install tests only on throwaway systems | 2026-12-12 |
| Legacy Pentest names removed | 2026-12-14 |
| Code signing through SignPath Foundation; a release is published only by CI on a `v*` tag equal to `make print-version` | 2026-12-15 |

### Carried Forward

- SignPath Foundation is not set up, so 0.7.0 ships unsigned and SmartScreen warns. Signing `uninstall.exe` comes
  after that.
- The real VS Code check on Windows (10-02's checkpoint, answered "later").
- The winget submission (after 0.7.0).
- The tag check and the release job have never run; Phase 25 runs them.
- Windows: paths over 260 characters; `clang` is found only as `clang.exe`.
- Windows speed: allocation-heavy code is ~3× slower than on Linux (UCRT malloc). The first run takes 1.6 s, which
  an embedded precompiled runtime object would cut.
- lintian notes on the `.deb` (`malformed-contact` by choice, `no-changelog`, `no-manual-page`).
- `bench/run.sh`'s generator writes M1 syntax and rewrites 7 tracked files (10-01).

Archive: [milestones/v0.4.0-ROADMAP.md](milestones/v0.4.0-ROADMAP.md)

---

## ✅ v0.5 Native Interop

**Completed:** 2026-12-19 (code-complete with Phase 14); closed 2026-12-30
**Duration:** 4 days of work, 2026-12-15 → 2026-12-19
**Not released on its own:** the work is in the `v0.4.0` tag (`96bd795`), which was never published. It ships in
cstar 0.7.0 (Release 0.7.0).

### Stats

| Metric | Value |
|--------|-------|
| Phases | 4 (interop design, C functions, `extern`, memory) |
| Plans | 7 (1 + 2 + 2 + 2) |
| Commits | 50 since `22319e2`, up to `96bd795` |
| Repository diff | 332 files, +13,292 / −136 |
| Test suite (Linux) | 403 checks (387 cases + 16) → **486** at the end of 14-02 (463 cases at `96bd795`); smoke 1419 → **1625**; docs 372 links + 64 samples |
| Builtins | 80 → **83** (`buffer`, `buffer_from`, `proc_open`) |
| Known issues | 0 open → **2** (11 and 12, found in 14-01) |

### Key Accomplishments

- **A design approved before the code.** SPEC §4.5 and §15 were approved, every mechanism was prototyped first
  (`tests/spikes/interop/`), and the GC rules are in `docs/internals/runtime.md`.
- **C functions.** `cfunc` with a C body and `cinclude` handle:
  - every §15.2 number type, bool, None, text and bytes;
  - `cstar_raise` from C;
  - errors at the cstar call line and C diagnostics at `.cst` lines;
  - local headers in the run-cache key.
- **Shared libraries.** `extern "lib":` blocks call through typed C pointers, with no libffi.
  - A library is loaded at the first call and retried after a failure.
  - Windows searches only the program's folder and System32.
  - `ptr` is an opaque type.
- **Raw memory.** `buffer(n)` and `buffer_from(x)` give typed little- and big-endian access and are passed to C
  with no copy.
- **Other processes.** `proc_open(pid)` reads and writes another process's memory, all or nothing, on Linux and
  Windows. The collector closes the handles. All of SPEC §15 is done.
- **Windows green in CI** on main run 50580043793, after one round of fixes (recorded in `670e84d`).

### Key Decisions

| Decision | Date |
|----------|------|
| Native interop = C-bodied functions + typed `extern` declarations (no libffi) + `buffer` + other-process memory; no new reserved words | 2026-12-15 |
| SPEC §15 approved as drafted: lazy library loading, Windows searches the program folder + System32, little-endian buffers, no `ptr` arithmetic, no callbacks/structs/variadic functions/threads | 2026-12-16 |
| A cfunc is a FuncDecl with a C body; long text copies for C are protected GC blocks | 2026-12-16 |
| Local headers key the run cache; externs bind typed slots at the first call, and the cache key covers the source path and the resolved library paths | 2026-12-18 |
| Process memory writes are all or nothing; Windows library paths use `\`; one test expectation per case for both OSes | 2026-12-19 |

### Carried Forward

- What SPEC §15.9 leaves out: callbacks from C, structs, variadic functions, threads.
- Known issues 11 (`repr()` of vectors) and 12 (unused variables in the generated C). (Both fixed 2026-12-27, in
  v0.7.)

Archive: [milestones/v0.5.0-ROADMAP.md](milestones/v0.5.0-ROADMAP.md)

---

## ✅ v0.6 Built-in Server & JSON

**Completed:** 2026-12-27 (code-complete with Phase 19); closed 2026-12-30
**Duration:** 7 days of work, 2026-12-20 → 2026-12-27
**Not released on its own:** it ships in cstar 0.7.0 (Release 0.7.0).

### Stats

| Metric | Value |
|--------|-------|
| Phases | 5 (JSON, TCP sockets, event loop, HTTP server, speed and the process manager) |
| Plans | 14 (2 + 2 + 2 + 2 + 6) |
| Commits | 100 since `96bd795`, up to `c437da8` |
| Repository diff | 248 files, +26,949 / −683 |
| Test suite (Linux) | 486 checks → **553** (514 cases + 39); smoke 1625 → **1775**; docs 411 links + 72 samples |
| Builtins | 83 → **92** (`json_text`, `json_parse`, `tcp_connect`, `tcp_listen`, `after`, `every`, `run_loop`, `stop_loop`, `http_app`) |
| Known issues | 2 open → **2** (11 and 12) |

### Key Accomplishments

- **JSON in and out.** `json_text` and `json_parse` match Python 3.12 byte for byte: values, errors and positions.
  A differential found 0 differences over 780,000 generated cases.
- **TCP sockets.** `tcp_connect` and `tcp_listen` are blocking with timeouts and handle IPv4/IPv6 and DNS. The
  OSError texts are the same on Linux and Windows.
- **An event loop.** Node-style callbacks, `after`/`every` timers and `run_loop`/`stop_loop`, on epoll and WSAPoll.
  Nothing extra ships.
- **An HTTP server.**
  - `http_app()` with routes and path parameters, and Flask-style return values.
  - Keep-alive and pipelining, plus the automatic error replies.
  - `app.static` for files.
- **Speed against Node.js, measured** (`docs/performance/vs-node.md`).
  - The HTTP server serves 1.44–1.98× as many requests as Node.js.
  - Size-class GC pages, 128-byte instances, method site caches and an object number lane bring records to
    1.29× / 1.50× (kernel / wall), wordfreq to 0.91× / 1.05× and particles to 0.90× / 1.24×.
- **A process manager.**
  - `cstar start/stop/restart/delete/list/logs` keeps programs running without a terminal, restarts them after a
    crash and keeps their logs.
  - `cstar enable/disable` starts them with the computer.
- **Windows green in CI** in every job, run 52063039468.

### Key Decisions

| Decision | Date |
|----------|------|
| JSON = two shadowable builtins matching Python 3.12 byte for byte, proven by a differential; JSON floats get their own repr writer and print is unchanged | 2026-12-20 |
| HTTP server = an app object with Flask-style returns, static files as one method; Winsock send calls capped at 64 KiB | 2026-12-21 |
| Instance attribute names live in program-wide shapes (limit 4096); `cs_value` stays 32 bytes | 2026-12-23 |
| Process manager = one supervising cstar process per app, alive while it holds a file lock; the environment is never stored | 2026-12-24 |
| Start at boot is opt-in per app, with no root or administrator rights | 2026-12-25 |

### Carried Forward

- ptrlist runs at 0.85× (kernel) / 0.78× (wall) of Node.js.
- Programs cannot react to `cstar stop` (no signal handling in the language).
- Decisions still open:
  - `http_app` replies have no `Date` header;
  - cstar's float display differs from Python's repr for some values.
- saxpy pen-fused peaks at 584 MB against C's 130 MB.
- `httpload.exe` has never run on Windows.
- Known issues 11 and 12. (Fixed 2026-12-27, in v0.7.)

Archive: [milestones/v0.6.0-ROADMAP.md](milestones/v0.6.0-ROADMAP.md)

---

## ✅ v0.7 Package Manager

**Completed:** 2026-12-27, on your decision, with Phase 23 (hosted registry, signing) deferred to the backlog
**Duration:** 1 day (2026-12-27)
**Not released:** the version is still 0.4.0, and there is no `v0.7.0` tag, because a `v*` tag starts the release
job and must equal `make print-version`. v0.4, v0.5 and v0.6 are code-complete and not closed; they wait on
publishing 0.4.0.
(2026-12-30: ships in cstar 0.7.0; v0.4–v0.6 are closed above.)

### Stats

| Metric | Value |
|--------|-------|
| Phases | 3 of 4 (manifest and lock file, add and install, new projects and publishing); Phase 23 deferred |
| Plans | 6 (2 + 2 + 2) |
| Commits | 33 since `c437da8`, up to `dcda57d` |
| Repository diff | 135 files, +8,619 / −371 |
| Test suite (Linux) | 553 checks (514 cases + 39) → **586** (530 + 56); smoke 1775 → **1786**; docs 446 links, 72 samples, 36 commands |
| Known issues | 11–14 fixed; **15 open** (found at the close) |

### Windows at the close

- CI run 52086431425 on `0e042b0` (the end of plan 22-01): every job green except `windows-test`. There all 514
  cases passed and 7 of 37 end-to-end checks failed.
- Cause: the harness gave cstar the `mingw64/bin/git.exe` of Git Bash, which needs `sh` on `PATH` for `file://`
  repositories. Seven checks use git; a stand-in git with the same error fails the same seven on Linux, with the
  same messages.
- The harness now uses Git's `cmd` folder, as a normal installation does. This has not run on Windows. Until it has,
  `cstar install` and `cstar add` are unproven there, and so are plan 22-02 and the fixes of issues 11, 12 and 14.

### Key Accomplishments

- **Packages by name.** `cstar.toml` names packages in local folders and from git, and `import` finds them (SPEC §16).
- **The same code for everyone.** `cstar.lock` pins commit and checksum, and changed files are refused.
- **`cstar install` and `cstar add`** choose versions, download with git and run nothing from a package.
- **`cstar new`** makes a program or a package that runs at once and overwrites nothing.
- **A publishing guide that is run as a test**, from an empty folder to a version that others can add.
- **An uncaught error in an imported file names that file** (known issue 13), at no cost while a program runs.
- **Known issues 11, 12 and 14 fixed**: `repr()` of vectors, unused variables in the generated C, name clashes.

### Key Decisions

| Decision | Date |
|----------|------|
| Lowest version that satisfies everyone, one per program, fixed by commit and checksum; compiling never uses the network | 2026-12-27 |
| cstar never writes into a project through a link; a package never takes the name of one used from another URL | 2026-12-27 |
| Publishing is git only: one tag for each version, and a pushed tag never moves | 2026-12-27 |
| One number stands for file and line; an imported file is named by its full path | 2026-12-27 |
| Phase 23 deferred: packages work from any git server without one | 2026-12-27 |

### Carried Forward

- Push, and get `windows-test` green (yours to push).
- Phase 23: hosted registry, signatures, `cstar publish`.
- Known issue 15: two first runs of one program at the same moment. (Fixed after the close, 2026-12-27.)
- README.md and INSTALL.md start with `cstar new` when 0.7 is released.
- No package has been installed from a public server yet.

Archive: [milestones/v0.7.0-ROADMAP.md](milestones/v0.7.0-ROADMAP.md)

---
