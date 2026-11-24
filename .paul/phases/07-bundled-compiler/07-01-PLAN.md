---
phase: 07-bundled-compiler
plan: 01
plan_type: execute
wave: 1
depends_on: ["06-02"]
files_modified:
  - tools/sdk/make-toolchain.sh (new — trims the chosen compiler to an x86-64 C toolchain)
  - Makefile (`make sdk` → build-win/sdk/; test-windows runs the SDK)
  - src/platform.h, src/platform_win.cpp, src/platform_posix.cpp, src/main.cpp (find the bundled compiler)
  - tests/run_tests_windows.sh (the real Windows compiler instead of the forwarding shim)
  - tools/wsl-clang.c (removed, if the SDK compiler replaces it)
  - SPEC.md §10, docs/development/building-and-testing.md, docs/guide/cli.md, CHANGELOG.md, CLAUDE.md
autonomous: false
description: "Measure the Windows compiler candidates (trimmed llvm-mingw, zig cc, TinyCC), choose one at a checkpoint, and ship it inside a self-contained SDK folder that cstar.exe uses without anything on PATH; the Windows suite runs against that real compiler"
type: Plan
about: "cstar"
---

<objective>
## Goal
A self-contained Windows SDK folder (`build-win/sdk/`). It holds `cstar.exe` and a C compiler, and needs nothing on
`PATH` and nothing installed. `cstar run hello.cst` works from it on a clean Windows machine. The compiler is chosen
at a checkpoint from measured numbers, and every test program passes against it.

## Purpose
This is the v0.4 promise: "install once, no separate compiler". Until now Windows runs borrowed the compiler from
WSL through a test-only forwarding `clang.exe`. This plan makes the SDK own a real Windows compiler, so Phase 9 (CI)
and Phase 10 (the installer) package something that already works.

## Output
- Measurements for each candidate, recorded in the SUMMARY:
  - download and unpacked size;
  - cold and warm compile time;
  - the speed of the programs it produces;
  - whether the whole suite passes.
- `make sdk` → `build-win/sdk/`, containing `bin/cstar.exe`, `toolchain/` (the trimmed compiler and its licences) and
  a README.
- The driver looks for the compiler next to itself first (`<sdk>/toolchain/bin/clang.exe`), then on `PATH`.
- `make test-windows` runs every case through the SDK's own compiler.
</objective>

<context>
## Project Context
@.paul/PROJECT.md
@.paul/STATE.md
@.paul/phases/06-portable-runtime/06-02-SUMMARY.md — the Windows runtime, make test-windows, the forwarding shim

## Source Files
@src/main.cpp — the two `run_command({"clang", ...})` calls (runtime object ~251, link ~280)
@src/platform_win.cpp — `find_program` (PATH-only lookup, `.exe` added), `run_command`
@Makefile — `windows`, `test-windows`, `WINCC`
@tests/run_tests_windows.sh — puts `build-win/wsl-clang` first on `PATH`

## Survey (2026-11-24, release metadata)
| Candidate | Download | Notes |
|---|---|---|
| llvm-mingw 20261104, Windows-hosted (ucrt, x86_64) | 191 MB zip | The compiler `cstar.exe` is already built with (clang 23.1.5). It carries four targets, and the Linux-hosted copy shows the arm/i686 trees plus libc++ are ~200 MB of the unpacked size, so trimming to x86-64 C only should shrink it a lot |
| zig 0.17.1, Windows | 100 MB zip | `zig cc` wraps clang and builds the MinGW CRT from source on first use (cached); its own flag handling; MIT licence |
| TinyCC 0.9.27 | < 1 MB | Last release 2017; no GCC vector extensions, so it cannot compile the runtime's SIMD kernels |

**How Windows runs:** the driver finds `clang` by searching `PATH` for `clang.exe`. A clang from llvm-mingw's Windows
build targets `x86_64-w64-windows-gnu` and finds its headers and libraries relative to its own folder, so a
self-contained tree works without configuration.

**Nothing is installed on Windows.** The downloads live in WSL (`/root/toolchains`). `make sdk` copies the trimmed
compiler into the git-ignored `build-win/sdk/`, a build product like `cstar.exe` itself: there are no system
changes, no `PATH` edits and no registry. Windows then runs `build-win/sdk/bin/cstar.exe` and its compiler directly,
for the tests.
</context>

<acceptance_criteria>

## AC-1: The candidates are measured
```gherkin
Given the Windows-hosted llvm-mingw (full and trimmed to x86-64 C), zig 0.17.1 and TinyCC
When  each compiles the runtime and the test programs on Windows (through cstar.exe, without the WSL shim)
Then  the SUMMARY records, for each one: download size; unpacked size; time to compile the runtime object (cold)
      and a small program (warm); the speed of three benchmark programs against Linux; and whether all 369 cases
      plus the HTTP check pass. A candidate that cannot compile the runtime is recorded with its error.
```

## AC-2: The compiler is chosen
```gherkin
Given the measurements
When  you choose at the checkpoint
Then  the choice and its reasons are recorded in STATE and PROJECT, and SPEC §10 names the bundled compiler
```

## AC-3: A self-contained SDK folder
```gherkin
Given `make sdk` run in WSL
When  it finishes
Then  build-win/sdk/ holds bin/cstar.exe, toolchain/ (the chosen compiler trimmed to what x86-64 C needs, with its
      licence files) and a short README
And   with PATH reduced to C:\Windows\System32 (no compiler anywhere), `build-win\sdk\bin\cstar.exe run hello.cst`
      compiles, caches and runs, and `build` writes a working hello.exe
And   cstar.exe looks for the compiler next to itself first, then on PATH (SPEC §10); a missing bundle with no clang
      on PATH still gives the existing message and exit 1
```

## AC-4: The suite runs on the real Windows compiler
```gherkin
Given make test-windows
When  it runs every case through build-win/sdk/bin/cstar.exe with only Windows' own folders on PATH
Then  369/369 cases, the end-to-end checks and the HTTP check pass, with no CR in any stderr
And   the forwarding shim is no longer used (removed if nothing else needs it)
And   Linux: make test 384/0, A/B 368/368; smoke 1363/0; check_docs 0 broken; a fresh clone (make, make test,
      make windows, make sdk, make test-windows) passes
```

</acceptance_criteria>

<tasks>

<task type="auto">
  <name>Task 1: Measure the candidates</name>
  <files>tools/sdk/make-toolchain.sh</files>
  <action>
    **Downloads** (into WSL `/root/toolchains`; SHA-256 recorded):
    - `llvm-mingw-20261104-ucrt-x86_64.zip`;
    - `zig-x86_64-windows-0.17.1.zip`;
    - the TinyCC 0.9.27 win64 binary.

    **`tools/sdk/make-toolchain.sh <llvm-mingw-win dir> <out dir>`** copies only what compiling and linking x86-64 C
    needs:
    - `clang.exe` and `lld`, with any DLLs they load (check with llvm-readobj);
    - the clang resource headers and builtins for x86_64;
    - `x86_64-w64-mingw32/` (CRT, import libraries) and the generic MinGW headers.

    It leaves out libc++, the arm/i686/aarch64 trees, lldb, clangd and the other tools. LICENSE files are kept. Then:
    - prove the trimmed tree by compiling the runtime with it;
    - drop anything it turns out to need from the "left out" list, and say so.

    **Measure on Windows.** For each candidate, put its compiler (or, for zig, a `clang.exe` wrapper that runs
    `zig cc -target x86_64-windows-gnu`) first on a `PATH` limited to System32, through cmd/`WSLENV`:
    - sizes: zip, full unpacked, trimmed unpacked, and the trimmed tree zipped;
    - cold: the first `cstar.exe run` of a fresh program with an empty cache (includes the runtime object);
    - warm: a second program with the runtime cached;
    - three benchmarks (an arithmetic loop, allocation, text building), timed inside the program after a warm-up,
      against Linux;
    - the whole case list plus HTTP through `make test-windows` pointed at that compiler.

    For TinyCC: one compile of `cstar_rt.c`, with the first errors recorded.

    Avoid: changing the driver yet; anything installed or registered on Windows.
  </action>
  <verify>
    - A measurement table exists for every candidate.
    - The trimmed llvm-mingw tree compiles the runtime and passes the suite (if it does not, report why).
  </verify>
  <done>AC-1</done>
</task>

<task type="checkpoint:decision" gate="blocking">
  <decision>Which compiler does the Windows SDK bundle?</decision>
  <context>
    The bundled compiler is most of the SDK's size and decides the first-run delay and the speed of every program.
    The measured numbers from Task 1 are shown at this point. Expected shape: trimmed llvm-mingw is the same clang
    used everywhere else, and its size is what is in question; zig is one download but a different driver and a
    slower first run; TinyCC cannot compile the runtime.
  </context>
  <options>
    <option id="llvm-mingw">
      <name>Trimmed llvm-mingw (clang + lld + MinGW-w64, x86-64 C only)</name>
      <pros>Exactly the compiler cstar.exe is built with and tested against; -O3 -march=native unchanged; no wrapper; Apache-2.0 with LLVM exception plus MinGW-w64's permissive licences</pros>
      <cons>The largest download of the working options (measured in Task 1)</cons>
    </option>
    <option id="zig">
      <name>zig cc</name>
      <pros>One self-contained download; cross-compiles anywhere</pros>
      <cons>Builds its CRT on first use (slower first run); a wrapper or driver changes for its flags; a second compiler family to test</cons>
    </option>
  </options>
  <resume-signal>Select: llvm-mingw or zig</resume-signal>
</task>

<task type="auto">
  <name>Task 2: The SDK folder, and a driver that finds its compiler</name>
  <files>SPEC.md, src/platform.h, src/platform_win.cpp, src/platform_posix.cpp, src/main.cpp, Makefile, tools/sdk/make-toolchain.sh, tests/run_tests_windows.sh, tools/wsl-clang.c</files>
  <action>
    **SPEC §10 first:** the compiler is looked up as `<directory of the cstar executable>/../toolchain/bin/clang[.exe]`
    (the SDK layout), then on `PATH`. The same rule applies on Linux, where it is harmless with no bundle. §10's
    Windows list names the bundled compiler and the SDK layout.

    **Driver:** `platform::compiler()` returns the full path of the bundled clang when it exists (from
    `self_identity`'s module path), else `"clang"`. Both `run_command` calls in `main.cpp` use it. The runtime-object
    cache key gains the compiler's identity (path, size and mtime), so a changed compiler re-keys its objects.

    **`make sdk`** (in WSL), producing `build-win/sdk/`:
    - `bin/cstar.exe`;
    - `toolchain/`, from `make-toolchain.sh` over the chosen download (`TOOLCHAIN_WIN` overrides where it is);
    - `README.txt`: what the folder is, and "add bin to PATH or run bin\cstar.exe".

    **`make test-windows`** depends on `sdk`, and `run_tests_windows.sh` uses `build-win/sdk/bin/cstar.exe`:
    - with a `PATH` of System32 only, proving no other compiler is used;
    - plus an end-to-end check that `cstar.exe` reports "clang was not found" when the toolchain folder is hidden
      and `PATH` has none.

    Remove `tools/wsl-clang.c` and its Makefile rule if nothing else uses them.

    Avoid: Linux behaviour changes (A/B); a compiler path baked in at build time; `PATH` or registry edits.
  </action>
  <verify>
    - With `PATH`=System32 only: hello run, then build, then the `.exe` run directly.
    - make test-windows: 369/369 + end-to-end (incl. HTTP and the no-compiler check).
    - Linux: make test 384/0; A/B 368/368.
  </verify>
  <done>AC-2 (recorded in SPEC), AC-3, AC-4</done>
</task>

<task type="auto">
  <name>Task 3: Document the SDK; prove it from a fresh clone</name>
  <files>docs/development/building-and-testing.md, docs/guide/cli.md, CHANGELOG.md, CLAUDE.md</files>
  <action>
    - **building-and-testing:**
      - "Building the Windows SDK" (make sdk, the toolchain download, what is trimmed and why, sizes);
      - "Testing on Windows" now uses the SDK compiler.
    - **cli.md:** the compiler lookup (bundled, then `PATH`).
    - **CHANGELOG:** Added — the self-contained Windows SDK folder with a bundled compiler.
    - **CLAUDE.md:** `make sdk`; the Windows status line.
    - The Installing guide stays as it is until there is an installer (Phase 10).
  </action>
  <verify>
    - smoke 1363/0; check_docs 0 broken.
    - Fresh clone (make, make test, make windows, make sdk, make test-windows, check_docs) all green.
  </verify>
  <done>AC-4 (gates), docs</done>
</task>

</tasks>

<boundaries>

## DO NOT CHANGE
- **The language and its outputs:** the runtime and generated C (Linux A/B must stay 368/368), the front end, SPEC
  section numbers and quoted messages.
- **Other plans' files:** `.github/workflows/ci.yml` (Phase 9); the Installing guide (Phase 10).
- **Windows itself:** nothing installed, registered or added to `PATH`. Downloads stay in WSL, and the SDK is a build
  product in the git-ignored `build-win/`.
- **Git:** nothing is pushed without your approval.

## SCOPE LIMITS
- **No installer, signing or winget** (Phase 10).
- **No precompiled runtime object for the SDK.** A distributed build cannot use `-march=native` from the build
  machine; that design goes to 07-02 or Phase 10. The first run compiles the runtime, as today.
- **No allocator work** (deferred speed item).
- **No Linux bundle:** Linux keeps the system clang. The lookup rule is shared but finds nothing there.
</boundaries>

<verification>
Before declaring the plan complete:
- [ ] A measurement table for every candidate in the SUMMARY (sizes, cold/warm, speed, suite result)
- [ ] Compiler chosen at the checkpoint; STATE, PROJECT, SPEC §10
- [ ] build-win/sdk works with PATH = System32 only: run, build, the .exe
- [ ] make test-windows through the SDK: 369/369 + end-to-end incl. HTTP and no-compiler
- [ ] Linux make test 384/0; A/B 368/368; smoke 1363/0; check_docs 0 broken; fresh clone green
</verification>

<success_criteria>
- A Windows user can run cstar from one folder with nothing else installed
- The bundled compiler was chosen on measured numbers
- No regressions on Linux
</success_criteria>

<output>
After completion, create `.paul/phases/07-bundled-compiler/07-01-SUMMARY.md`
</output>
