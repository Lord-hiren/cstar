---
description: "cstar — milestone and phase structure"
type: Roadmap
about: "cstar"
---

# Roadmap: cstar

## Overview

From a Linux-only compiler called Pentest to cstar: a cross-platform SDK with native interop, a built-in
server, packages, GPU-accelerated AI and user-defined rules. Milestones are ordered by priority. Each one
unlocks the next:

- **The rename comes first** because it's cheapest now.
- **The SDK builds the platform layer** that everything after it depends on.
- **FFI makes calling libraries easy**, including CUDA, Vulkan, ONNX and sockets.
- **Packages ship before GPU work** so GPU libraries can be distributed as packages.
- **User-defined rules come last**: they're the hardest milestone and nothing depends on them.

## Milestones

| # | Version | Name | Phases | Status |
|---|---------|------|--------|--------|
| 1 | v0.3 | cstar Foundation | 1–4 | ✅ Complete (2026-11-17; released 0.3.0) |
| 2 | v0.4 | Cross-platform SDK | 5–10 | ✅ Code-complete (2026-12-15; 0.4.0 tagged locally, publish pending) |
| 3 | v0.5 | Native Interop | 11–14 | ✅ Code-complete (2026-12-19; all of SPEC §15; Windows CI of Phases 11–14 pending push) |
| 4 | v0.6 | Built-in Server & JSON | 15–19 | ✅ Code-complete (2026-12-27; Linux and Windows CI green; milestone close pending) |
| 5 | v0.7 | Package Manager | 20–22 | ✅ Complete (2026-12-27; Phase 23 deferred; Windows CI green 2026-12-29, run 52460550490; released with 0.7.0) |
| 6 | 0.7.0 | Release 0.7.0 | 24–25 | 🚧 In progress (created 2026-12-29) |
| 7 | v0.8 | Tensors & Auto-GPU | 26–30 | 📋 Planned |
| 8 | v0.9 | AI Training | 31–34 | 📋 Planned |
| 9 | v0.10 | User-defined Rules | 35–38 | 📋 Planned |

## Current Milestone

**Release 0.7.0** (0.7.0)
Status: 🚧 In Progress (created 2026-12-29)
Phases: 0 of 2 complete

**Goal:** Ship everything built since 0.3.0 as one tested, published release, cstar 0.7.0: the Windows SDK and
installers (v0.4), C interop and memory (v0.5), JSON, TCP, the event loop, the HTTP server and the process
manager (v0.6), and packages (v0.7).

**Done when:**
- `cstar --version` prints `cstar 0.7.0`; CHANGELOG.md has its `[0.7.0]` section; SPEC and the docs describe
  0.7.0 as released (historical feature tags such as `(0.2.1)` stay).
- v0.4, v0.5 and v0.6 are closed in MILESTONES.md.
- The tag `v0.7.0` is on GitHub, CI's `release` job published the GitHub Release from the files it tested
  (unsigned), and the published files download, match `SHA256SUMS` and install.

| Phase | Name | Plans | Status | Completed |
|-------|------|-------|--------|-----------|
| 24 | Release readiness | 1/2 | In progress | - |
| 25 | Publish 0.7.0 | TBD | Not started | - |

**Constraints** (your choices, 2026-12-29):
- No 0.4.0 release: the `v0.4.0` tag (`96bd795`) stays as history and is never moved or deleted.
- Unsigned: SmartScreen warns until SignPath Foundation is set up.
- Pushing, tagging and publishing only with your approval; `main` only fast-forwards.
- Not in this milestone: a package installed from a public server over https, the README.md/INSTALL.md rewrite
  around `cstar new`, the real VS Code check on Windows, the winget submission.

## Next Milestone

v0.8 Tensors & Auto-GPU (phases 26–30) follows the release.

### Previous milestone: v0.6

**v0.6 Built-in Server & JSON** (v0.6.0)
Status: ✅ Code-complete — Phase 15 ✅ (2026-12-20), Phase 16 ✅ (2026-12-21); Phase 17 ✅ (2026-12-21); Phase 18 ✅ (2026-12-22); Phase 19 ✅ (2026-12-27; 19-01 ✅ 2026-12-22: Node.js baseline recorded; 19-02 ✅ 2026-12-23: size-class pages; 19-03 ✅ 2026-12-23: smaller instances; 19-04 ✅ 2026-12-24: the records gap; 19-05 ✅ 2026-12-24: the process manager on Linux; 19-06 ✅ 2026-12-27: start at boot, Windows green)
Phases: 5 of 5 complete (details under Planned Milestones → v0.6)

v0.4 and v0.5 are code-complete too; their milestone closes wait on publishing 0.4.0 (below: the v0.4 record).

### Previous milestone: v0.4 Cross-platform SDK (v0.4.0)
Status: ✅ All phases complete — publishing v0.4.0 pending your push
Phases: 6 of 6 complete

**Goal:** Anyone can install cstar on Windows (or Linux) with one installer and run `cstar run hello.cst` — no
WSL, no separately installed C compiler. Windows is the focus; Linux keeps working at every step.

**Done when:**
- On a clean Windows 10/11 x64 machine: run the installer, open a new terminal, and `cstar run hello.cst` and
  `cstar build hello.cst` work, with nothing else installed
- The same test suite passes natively on Windows and Linux in CI
- The VS Code extension's diagnostics and Run button work on Windows without configuration
- `winget install cstar` (or the `.msi` from GitHub Releases) installs it; Linux gets a tarball or `.deb`

| Phase | Name | Plans | Status | Completed |
|-------|------|-------|--------|-----------|
| 5 | Platform layer in the driver | 2/2 | ✅ Complete | 2026-11-17 |
| 6 | Portable runtime | 2/2 | ✅ Complete | 2026-11-24 |
| 7 | Bundled C compiler and preview installers | 2/2 | ✅ Complete | 2026-12-07 |
| 8 | Program arguments and environment | 2/2 | ✅ Complete | 2026-12-08 |
| 9 | Cross-platform tests and CI | 2/2 | ✅ Complete | 2026-12-13 |
| 10 | Installers, legacy-name removal and the v0.4.0 release | 5/5 | ✅ Complete | 2026-12-15 |

## Phase Details

### Phase 5: Platform layer in the driver

**Focus:** `cstar.exe` builds and runs on Windows. The driver's Linux-only parts get a portable layer with a
Windows and a POSIX implementation:
- process start: Windows has no `fork`/`exec`/`fexecve`, so it uses `CreateProcess` with exit-code passthrough;
- temp folders, paths (`\`, drive letters), and the cache location (`%LOCALAPPDATA%\cstar`);
- a built-in SHA-256 (no external `sha256sum`);
- the CPU fingerprint read through `cpuid` instead of `/proc/cpuinfo`.

**Research:** Likely. How is `cstar.exe` itself built on Windows (clang + MinGW-w64/UCRT vs MSVC), and does the
cache-less cleanup of #8 (unlink + `fexecve`) need a different design?
**Plans:**
- [x] 05-01: One platform layer for the driver (POSIX implementation) and a built-in SHA-256 instead of `sha256sum` — 2026-11-17 (A/B 368/368)
- [x] 05-02: llvm-mingw toolchain (checkpoint), `cpuid` CPU fingerprint, `platform_win.cpp`, Windows paths (`;` list separator, `\`, drive letters), a native `cstar.exe` via `make windows` — 2026-11-17 (`--version`/usage/`check` identical to Linux: 0 unexplained differences over 374 files; Linux A/B 368/368)

**Result:** ✅ Complete 2026-11-17. The process-model question is answered: on Windows the program runs as a child,
its exit code is passed on, and a cache-less binary is deleted after it exits.

### Phase 6: Portable runtime

**Focus:** `cstar_rt.c` compiles and behaves identically on Windows: files, `input()`, `time()`/`clock()`, the GC
and its stack handling, SIMD lanes, exit codes and error output. The HTTP builtins also need a Windows
implementation.
**Research:** Likely. WinHTTP (built into Windows, nothing to ship) vs bundling libcurl. Output must stay
byte-identical, including `\n` and never `\r\n` in program output unless the program writes it.
**Plans:**
- [x] 06-01: the runtime on Windows (`cstar_rt_win.c`: binary std streams, UTF-8 console, time/clock, UTF-8 paths,
  64-bit offsets), portable nan/inf spelling and CRLF-tolerant `input()`; every case through `cstar.exe run`
  (`make test-windows`, with a WSL-forwarding test `clang.exe`) — 2026-11-18 (369/369 on Windows; Linux A/B 368/368)
- [x] 06-02: HTTP builtins on Windows with WinHTTP (checkpoint), proven by a local echo-server test with
  byte-identical output on Linux and Windows (`http_local`, suite 384); a Linux `http_post(url, None)` stdin leak
  fixed — 2026-11-24

**Result:** ✅ Complete 2026-11-24. The whole runtime runs on Windows byte-identically to Linux, and HTTP uses
WinHTTP, so nothing extra is shipped. Programs need only Windows' own DLLs (UCRT, WinHTTP).

### Phase 7: Bundled C compiler and preview installers

**Focus:** The SDK carries the C compiler, so users install nothing else, and it ships as files you can share.
Preview installers for Windows and Linux were pulled forward from Phase 10 on 2026-11-26, at your request.
**Research:** Likely. TinyCC is tiny and fast but lacks the GCC vector extensions the SIMD kernels use.
Candidates:
- clang/LLVM (large);
- `zig cc` (clang plus Windows and Linux libc headers in one download);
- TinyCC for quick runs with a fallback.

The choice must keep `-O3` speed for `build`, and SDK size matters for the installer.
**Plans:**
- [x] 07-01: a self-contained `build-win/sdk/` with a trimmed llvm-mingw that `cstar.exe` finds by itself; the
  Windows suite runs on that real compiler. Re-planned 2026-11-26: the zig/TinyCC comparison was dropped to reach
  installers sooner (the original is `07-01-PLAN_superseded.md`). Done 2026-11-26: 300 MB (74 MB zipped), first
  run 1.5 s, 369/369 with nothing on `PATH`.
- [x] 07-02: preview installers you can share (`make dist`, version `0.4.0-preview.1`) — 2026-12-07.
  - Windows: an NSIS per-user setup (no admin; PATH through a C helper that keeps the rest byte for byte;
    clean uninstall) and a zip.
  - Linux: a `.deb` and a `.tar.gz` with `install.sh`; the driver is built on Ubuntu 22.04, so the packages
    need only glibc 2.34.
  - Each was tested by installing, running and uninstalling it: the setup on this PC (checkpoint), the `.deb`
    on a clean Ubuntu 22.04 with clang 14 (369/369).
- Later (Phase 10): first-run speed — a precompiled runtime object without the build machine's
  `-march=native`.

**Result:** ✅ Complete 2026-12-07. cstar installs on Windows with nothing else needed, and on Linux from a
package. Not yet published: tagging `v0.4.0-preview.1` and a GitHub pre-release are your decision. Two first-run
traps are documented and deferred: VS Code's Run button in a PowerShell terminal (Phase 10), and source files
saved as UTF-16 or with a BOM by Windows PowerShell 5.1 (a small lexer change, SPEC first; proposed for Phase 8).

### Phase 8: Program arguments and environment

**Focus:** Builtins to read program arguments and environment variables on both platforms (the CLI already passes
`argv`, but no builtin reads it). SPEC first, then code, the editor extension and tests.
**Research:** Unlikely
**Plans:**
- [x] 08-01: source files the way Windows tools save them: a leading UTF-8 BOM is ignored; UTF-16/UTF-32 files get
  `source file is UTF-16; save it as UTF-8` (SPEC §3.1 first; deferred from 07-02) — 2026-12-08 (392/0; Windows
  377/377; 8 cases that fail on 0.4.0-preview.1).
- [x] 08-02: `args()` and `env(name[, default])`, shadowable so `*args` keeps working (SPEC §5.11.10 first; editor and tests) — 2026-12-08
  (Linux 403/0, smoke 1384/0; the linker marks a module's own calls so the entry's `env` can't capture them).
  Verified on Windows the same day: 387/387 + 8/8, after a harness fix (WSLENV drops empty variables).

**Result:** ✅ Complete 2026-12-08, verified on both OSes. Programs read their arguments and environment the same way
on Linux and Windows, and source files saved by Windows tools work or explain themselves.

### Phase 9: Cross-platform tests and CI

**Focus:** The test harness runs natively on Windows as well as Linux (today it is bash), and CI runs a Windows +
Linux matrix of the four gates. The byte-exact `.out` comparisons must hold on Windows. CI also builds the
packages (`make dist`), with the Linux driver built on Ubuntu 22.04 (a container instead of 07-02's
`debootstrap` chroot) and the 191 MB llvm-mingw cached.
**Research:** Unlikely
**Plans:**
- [x] 09-01: the Windows harness runs natively in Git Bash as well as from WSL; CI cross-builds the SDK on Linux and
  runs the Windows suite on a real Windows runner, next to the Linux gates — 2026-12-09 (run 48360877143: 387/387
  + 8/8 on windows-2022).
- [x] 09-02: the packages in CI (`make dist`, the Linux driver built in an ubuntu:22.04 container) with install
  tests of the setup (Windows Server 2022/2025) and of the `.deb` and `.tar.gz` (Ubuntu 22.04/24.04, Debian 12)
  — 2026-12-12 (run 48931696352 on `1ddefc5`: all 8 jobs green; the `.deb` runs the suite 403/403 on each
  distribution, the setup passes 9/9 install checks on each Windows Server).

**Result:** ✅ Complete 2026-12-13 (unified). Every push is tested on Linux and real Windows, and builds and
install-tests the release packages on clean systems.

### Phase 10: Installers, legacy-name removal and the v0.4.0 release

**Focus:**
- **Installers:** the preview installers from 07-02 become release-grade — upgrades, a winget manifest, Scoop
  optional.
- **Release pipeline:** the installers are built in CI and attached to the GitHub Release.
- **Code signing**, so SmartScreen does not warn.
- **Editor:** the VS Code extension finds the SDK by itself, and its Run button works in a PowerShell terminal
  (today it sends `"cstar" run …`, which PowerShell rejects; found in 07-02).
- **Legacy names:** remove the `pentest` command, `.pen`/`.pent`, `$PENTEST_PATH` and the editor's `pentest.*`
  settings (promised "until v0.4"), together with D-11.
- **Docs and release:** INSTALL.md rewritten for the installers; release v0.4.0.

**Research:** Likely. WiX vs Inno Setup, the signing route (e.g. SignPath Foundation for open source), and the
winget submission.
**Plans:** (split 2026-12-13)
- [x] 10-01 (2026-12-14; CI pending push): remove the legacy Pentest names (`pentest` command, `.pen`/`.pent`, `$PENTEST_PATH`, editor `pentest.*`)
  and move the bench tooling to `.cst` / `build/cstar` (D-11) — planned 2026-12-13.
- [x] 10-02 (2026-12-14; CI and the VS Code check on Windows pending): the editor on Windows — Run in a PowerShell terminal, the extension finds the SDK by itself.
- [x] 10-03 (2026-12-14; Windows checks and winget validate pending CI): release-grade installers — upgrades tested on both OSes, the setup refuses while cstar runs, winget manifests (NSIS kept, no MSI).
- [x] 10-04 (2026-12-15; CI run pending a push, SignPath account "later"): code signing — two-round CI signing (exes, then the setup; sums and winget after), a test certificate until your SignPath project exists, the code-signing policy.
- [x] 10-05 (2026-12-15; publish pending your push): release pipeline — a `v*` tag makes CI rebuild, test and publish the GitHub Release; tags unsigned until SignPath; INSTALL.md; cstar 0.4.0 committed (2c5a001) and tagged `v0.4.0` locally.

**Result:** ✅ Complete 2026-12-15. The legacy names are gone, the editor works on Windows, the installers upgrade
cleanly and have winget manifests, CI can sign and publishes releases from the files it tested. cstar 0.4.0 is
committed and tagged; it is published when you push the branches, `main` and the tag. Open: the first CI run of
10-01–10-05, SignPath, the VS Code check on Windows.

### Phase 24: Release readiness

**Focus:** Everything a release commit needs before it is tagged:
- version 0.7.0 (`kVersion`; the Makefile and package names follow), CHANGELOG.md's *Unreleased* becomes
  `[0.7.0]`;
- a version sweep: current-version statements and status notes in SPEC, the docs, INSTALL.md's file names and
  the winget manifests in the repo move to 0.7.0; historical feature tags stay;
- v0.4, v0.5 and v0.6 closed in the records (MILESTONES.md entries, archives);
- every gate green locally and in CI on the release candidate.

**Research:** Unlikely
**Plans:**
- [x] 24-01: cstar 0.7.0 — the version, the `[0.7.0]` CHANGELOG section, a version sweep (never-published
  labels become 0.7.0, your choice 2026-12-29), every local gate and the 0.7.0 packages — 2026-12-29
  (d8e59d1, 6c40bd5; make test 587/0, smoke 1786/0, docs 455/72/36, make windows sdk dist 0 warnings)
- [ ] 24-02 (planned 2026-12-30): v0.4, v0.5 and v0.6 closed in the records; the branch pushed with your approval
  and CI green on it

### Phase 25: Publish 0.7.0

**Focus:** The release itself: the gated release commit, `main` fast-forwarded to it, the annotated tag `v0.7.0`
(equal to `make print-version`) pushed with your approval, CI's `release` job publishing the GitHub Release from
the tested files (unsigned), and a check that the published files download, match `SHA256SUMS` and install.
**Research:** Unlikely
**Plans:** TBD (defined during /paul:plan)

## Completed Milestones

<details>
<summary>v0.3 cstar Foundation — 2026-11-17 (4 phases, 11 plans; released as 0.3.0)</summary>

| Phase | Name | Plans | Completed |
|-------|------|-------|-----------|
| 1 | Dev environment & repo hygiene | 3/3 | 2026-11-04 |
| 2 | Rename to cstar | 5/5 | 2026-11-05 |
| 3 | Fix known issues | 2/2 | 2026-11-13 |
| 4 | Release v0.3.0 | 1/1 | 2026-11-17 |

Full phase details: [milestones/v0.3.0-ROADMAP.md](milestones/v0.3.0-ROADMAP.md); summary in
[MILESTONES.md](MILESTONES.md).

</details>

<details>
<summary>v0.7 Package Manager — 2026-12-27 (3 phases, 6 plans; not released)</summary>

| Phase | Name | Plans | Completed |
|-------|------|-------|-----------|
| 20 | Manifest and lock file | 2/2 | 2026-12-27 |
| 21 | Add and install | 2/2 | 2026-12-27 |
| 22 | New projects and publishing | 2/2 | 2026-12-27 |
| 23 | Hosted registry and package security | – | Deferred |

Archive: [milestones/v0.7.0-ROADMAP.md](milestones/v0.7.0-ROADMAP.md)

</details>

## 📋 Planned Milestones

### v0.5 Native Interop

**Goal:** Inline C, calls into any C library, and direct memory access.
**Prerequisite:** v0.4 complete
**Status:** ✅ 4 of 4 phases complete (Phase 11, 2026-12-16; Phase 12, 2026-12-18; Phases 13 and 14, 2026-12-19); SPEC §15 fully implemented; the real-Windows CI run of Phases 11–14 waits on a push

| Phase | Focus | Research |
|-------|-------|----------|
| 11 | ✅ Complete 2026-12-16 (1/1 plans) — Interop design: SPEC §4.5 + §15 approved, GC rules in runtime.md, prototypes in tests/spikes/interop/ (Linux runs, Windows builds) | Done in 11-01 |
| 12 | ✅ Complete 2026-12-18 (2/2 plans) — C functions (`cinclude`, `cfunc`) — split 2026-12-16 into 12-01 (✅ 2026-12-16): raw-C lexing, declarations and their errors, static C function + wrapper, number/bool types, `cinclude "<system>"`, `#line`, editor words; 12-02 (✅ 2026-12-18): text/bytes conversions, `cs_text_from_c`, `cstar_raise` with leak-free unwinding, local headers in the cache key, clang diagnostics and the gen.c-warning rule scoped to generated code | Done in 12-01/12-02 |
| 13 | ✅ Complete 2026-12-19 (2/2 plans; Windows CI pending push) — FFI: `extern` blocks — 13-01 (✅ 2026-12-18): library-name rules (an OS suffix filters paths too), lazy dlopen + resolve, typed pointers, the `ptr` type (also in cfunc), errors, Linux tests (libc/libm + a test .so the harness builds), the Windows loader cross-compiled only, and the run-cache fix (key covers the source path and resolved library paths); 13-02 (✅ 2026-12-19): Windows parity — OS-neutral ext_errors, `\` in resolved Windows paths, the Windows harness builds cstest.dll and checks the search rules end to end (extern_dll_search, extern_retry_win, extern_cache_win); the real-Windows CI run waits on a push | Done in 13-01/13-02 |
| 14 | ✅ Complete 2026-12-19 (2/2 plans; Windows CI pending push) — Memory: 14-01 (✅): the `buffer` type (heap kind, typed methods, indexing/slicing, bytes(b), no-copy C type, GC); 14-02 (✅): process memory — `proc_open` with all-or-nothing read/write/close on Linux (process_vm_readv/writev) and Windows (Read/WriteProcessMemory), collector-closed handles, second-process harness checks (other, denied, gone); 83 builtins | Done in 14-01/14-02 |

### v0.6 Built-in Server & JSON

**Goal:** Build HTTP APIs in a few lines, like Node.js or Flask.
**Prerequisite:** v0.5 complete

| Phase | Focus | Research |
|-------|-------|----------|
| 15 | ✅ Complete 2026-12-20 (2/2 plans; Windows green in CI run 52063039468) — JSON parse and stringify: 15-01 SPEC §5.11.11 + `json_text(value[, indent])`, byte-identical to Python `json.dumps` (0 diffs / 480 000 values); 15-02 `json_parse(source)` with Python 3.12 `json.loads` values, messages and positions (0 diffs / 300 000 documents); 85 builtins | Done in 15-01/15-02 |
| 16 | ✅ Complete 2026-12-21 (2/2 plans) — Cross-platform TCP sockets: 16-01 (✅ 2026-12-20) SPEC §5.11.12 + Linux (`tcp_connect`/`tcp_listen` → socket/listener objects, blocking + timeouts, IPv4/IPv6, DNS; Winsock cross-compiled; 4 MiB both ways vs Python; 87 builtins); 16-02 (✅ 2026-12-21) Windows parity: tcp_winsock/tcp_localhost_win in the Windows harness, CI run 50658706763 484/485 + 16/16 e2e, linux-install ::1 green; the send-timeout fix (64 KiB Winsock calls) green on Windows in CI run 52063039468; ~2 s refused connect in SPEC §10 | Done in 16-01/16-02 |
| 17 | ✅ Complete 2026-12-21 (2/2 plans; Windows green in CI run 52063039468) — Event loop: Node-style callbacks on sockets/listeners, timers (`after`/`every`), `run_loop`/`stop_loop`; own epoll + WSAPoll (no libuv); 17-01 (✅) SPEC §5.11.13 + Linux (519/0, loop_python 50 clients; loop_winsock written); 17-02 (✅) a failing wait raises `run_loop() failed:`, local gates green, the real-Windows run green in CI run 52063039468; 91 builtins | Done in 17-01/17-02 |
| 18 | ✅ Complete 2026-12-22 (2/2 plans; Windows green in CI run 52063039468) — HTTP server API: `http_app()` with routes and path parameters, request objects, Flask-style return values, HTTP/1.1 keep-alive/pipelining in the C runtime on the event loop; 18-01 (✅ 2026-12-21) SPEC §5.11.14 + core on Linux (529/0, http_python); 18-02 (✅ 2026-12-22) `app.static(prefix, folder)` with Content-Type table, index.html, 301, Last-Modified/304, real-path containment (531/0); http_winsock written, its Windows run green in CI run 52063039468; 92 builtins | Done in 18-01/18-02 |
| 19 | ✅ Complete 2026-12-27 (6/6 plans; Windows green in CI run 52063039468; 19-01 ✅ 2026-12-22: docs/performance/vs-node.md — HTTP server cstar 1.54–1.90× faster than Node.js, ptrlist 0.62–0.73×, wordfreq 0.19–0.26×; 19-02 ✅ 2026-12-23: GC blocks ≤ 512 B from size-class pages, wordfreq 4.74× faster and 0.90× / 1.07× of Node.js, server 1.44–1.98×; 19-03 ✅ 2026-12-23: 128-byte instances through shared shapes, records 4.04× and ptrlist 1.23× faster; ptrlist 0.75× and records 0.29× of Node.js in the kernel; 19-04 ✅ 2026-12-24: method site caches and the object number lane, records 4.70× faster and 1.29× / 1.50× of Node.js, particles 0.90× / 1.24×; 19-05 ✅ 2026-12-24: the process manager on Linux; 19-06 ✅ 2026-12-27: start at boot, and the process manager green on Windows) — Benchmarks, speed and a process manager (scope set 2026-12-22, your answers): benchmarks first (19-01: a C load generator, cstar vs the Node.js http module, ptrlist + a text-heavy wordfreq vs Node.js; Flask dropped); then speed work on the biggest gaps toward matching or beating Node.js (assumed target); and a pm2-style process manager (`cstar start/stop/restart/list/logs`, detached from the terminal on Linux and Windows, auto-restart on crash, log files, start at boot only when the user opts in) | Done in 19-01 to 19-06 |

### v0.7 Package Manager

**Goal:** The community can publish and install cstar packages.
**Prerequisite:** v0.6 complete

| Phase | Focus | Research |
|-------|-------|----------|
| 20 | ✅ 2026-12-27 — Manifest (`cstar.toml`) and lock file: 20-01 (✅ 2026-12-27, Linux) SPEC §16 for the whole design, the manifest reader, imports from local package folders; 20-02 (✅ 2026-12-27, Linux) `cstar.lock` and imports of installed packages | Done in 20-01 planning |
| 21 | ✅ 2026-12-27 — `cstar add` / `install` from git: 21-01 (✅ 2026-12-27, Linux) `cstar install`: version choice, download, `cstar.lock`; 21-02 (✅ 2026-12-27, Linux) `cstar add`: newest version, edit of `cstar.toml`, update | Done in 21-01 planning |
| 22 | ✅ 2026-12-27 — 22-01 (✅ 2026-12-27, Linux) `cstar new` for programs and packages, and a publishing guide that is run as a test; 22-02 (✅ 2026-12-27, Linux) known issue 13: an uncaught error in an imported file names that file | Done in 22-01 planning |
| 23 | ⏸ Deferred 2026-12-27 to the backlog — Hosted registry and package security (signing) | Likely |

### v0.8 Tensors & Auto-GPU

**Goal:** Tensor math that automatically uses any available GPU, falling back to the CPU.
**Prerequisite:** v0.7 complete and released (Release 0.7.0)

| Phase | Focus | Research |
|-------|-------|----------|
| 26 | `tensor` type on the CPU, built on the existing SIMD vectors | Unlikely |
| 27 | GPU backend choice: ggml vs vendor libraries vs our own | Likely |
| 28 | Device detection and auto-pickup (CUDA, ROCm, DirectML, Vulkan, CPU), loaded at runtime | Likely |
| 29 | Auto-offload of loops the compiler proves safe (exact-results rule) | Likely |
| 30 | Running pre-trained models (ONNX Runtime) | Likely |

### v0.9 AI Training

**Goal:** Train neural networks in cstar on any GPU.
**Prerequisite:** v0.8 complete

| Phase | Focus | Research |
|-------|-------|----------|
| 31 | Autograd | Likely |
| 32 | Layers, loss functions, optimisers | Unlikely |
| 33 | Data loading, batching, model save/load, ONNX export | Likely |
| 34 | Training benchmarks vs PyTorch | Unlikely |

### v0.10 User-defined Rules

**Goal:** Users can extend the language, like Lisp.
**Prerequisite:** v0.9 complete

| Phase | Focus | Research |
|-------|-------|----------|
| 35 | Operator overloading (`__add__`, `__eq__`, …) | Unlikely |
| 36 | Decorators | Unlikely |
| 37 | Templates (compile-time substitution) | Likely |
| 38 | Macros (code that runs at compile time) | Likely |

## Backlog (unscheduled)

- Phase 23, deferred from v0.7 on 2026-12-27: a hosted registry, package signatures, `cstar publish`
- Generators and async/await (may be pulled into v0.6 for the server)
- Inheritance, lambdas, multi-name `for a, b in …`, f-strings
- Standard library modules: `net`, `web`, `proc`, `parse` (SPEC §13)
- A direct LLVM backend (SPEC §13, Stage 2E)

---
*Roadmap created: 2026-11-04*
*Last updated: 2026-12-29 (Release 0.7.0 milestone created, phases 24–25; v0.8–v0.10 renumbered to 26–38)*
