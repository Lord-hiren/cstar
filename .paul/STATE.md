---
description: "cstar — current position and accumulated context"
type: ProjectState
about: "cstar"
---

# Project State

## Project Reference

See: .paul/PROJECT.md (updated 2026-12-19 — after Phase 14)

**Core value:** Write code as freely as JavaScript or Python and get speed that matches or beats C, on Windows and Linux.
**Current focus:** v0.5 Native Interop code-complete (all of SPEC §15). Open: push for the first Windows CI run of Phases 11–14, publish 0.4.0, then /paul:complete-milestone for v0.4 and v0.5

## Current Position

Milestone: v0.6 Built-in Server & JSON (started 2026-12-20; v0.4 and v0.5 code-complete, their closes wait on publishing)
Phase: 15 of 19 — 1st of 5 in v0.6 (JSON parse and stringify) — Planning
Plan: 15-01 created, awaiting approval
Status: PLAN created, ready for APPLY
Last activity: 2026-12-20 — Created .paul/phases/15-json/15-01-PLAN.md

Progress:
- v0.3 cstar Foundation: [██████████] 100% ✓ (released as 0.3.0)
- v0.4 Cross-platform SDK: [██████████] 100% (publish pending; tag v0.4.0 CI run 50581168193 failed in linux Build on a compiler warning — log not yet seen)
- v0.5 Native Interop: [██████████] 100% (Windows CI of 11–14 green on main run 50580043793)
- v0.6 Built-in Server & JSON: [░░░░░░░░░░] 0%
- Phase 15: [░░░░░░░░░░] 0%

## Loop Position

Current loop state:
```
PLAN ──▶ APPLY ──▶ UNIFY
  ✓        ○        ○     [Plan 15-01 created, awaiting approval]
```

## Accumulated Context

### Decisions

| Decision | Phase | Impact |
|----------|-------|--------|
| 2026-12-20 (15-01 planning, your answers): JSON as two flat shadowable builtins `json_parse(text)` and `json_text(value[, indent])`; output byte-identical to Python json.dumps (tested by a Python differential); v0.6 starts now on phase-15-json from main, v0.4/v0.5 closes later. Phase 15 = 15-01 (SPEC §5.11.11 for both + json_text) and 15-02 (json_parse) | Phase 15 | Builtins 83 → 85 |
| 2026-12-19 (CI fix round): first CI on main a3aa34e red in windows-test (3 CR cases, gc_cfn_text), linux-install 22.04/debian 12 (MAP_ANONYMOUS), windows-install (extension_finds_cli, red since the Phase 11 push, so the local v0.4.0 tag 2c5a001 has it too). Fixed on phase-14-memory, not pushed, main unchanged | Phase 14 | Push phase-14-memory for a CI run; v0.4.0 tag's windows-install would fail the release job |
| 2026-12-19 (your request "merge all with main"): local `main` fast-forwarded to phase-14-memory 09e87c4 (43 commits over 22319e2, Phases 11–14, no merge commit); every phase branch is contained; nothing pushed. main was fast-forwarded again after the Phase 14 transition commit | Phase 14 | You push main + the phase branches |
| 2026-12-19 (14-02 unify): Phase 14 and v0.5 code-complete. proc_open → CS_PROCESS (pid, open flag, Windows HANDLE; Linux holds none: /proc/<pid>/mem open = access check only); writes all-or-nothing by read-first + restore; reads into malloc scratch, GC bytes after success; fixed `is`/`id()` for buffers (bi_buffer_identity); procmem_other/denied/gone in both harnesses (denied as nobody via setpriv when root; SKIP fails under CI=true); 83 builtins. Two sessions applied 14-02 concurrently: no lost or duplicate commits, only the second Task 3's differences kept (09e87c4) | Phase 14 | First Windows CI run covers Phases 11–14 |
| 2026-12-19 (14-01 unify): 14-01 complete. Buffer index texts name the type (`buffer index out of range`); bool is not int for buffer methods and `b[i] = v`; repr(buffer) == display; `write()` is memmove; the generator marks hidden `<p>_len` used (also fixes bytes under -Wextra); err_cfn_not_yet deleted; no interim C type remains; builtins 82 (SPEC §3.5/§5.11.1 first) | Phase 14 | 14-02 reads/writes process memory into buffers; proc_open makes 83 |
| 2026-12-19 (14-01 planning, your answers): a buffer iterates and supports `in` like bytes; `b[i] = v` errors use Python's bytearray texts (`byte must be in range(0, 256)`, `'<t>' object cannot be interpreted as an integer`). Settled in the plan (SPEC first): buffer == bytes is False; unhashable; a zero-length buffer has a non-NULL address; accesses must fit wholly (IndexError names the offset); display `<buffer of N bytes>` as written. Phase 14 branch: phase-14-memory (from phase-13-ffi-extern b0f52ca) | Phase 14 | 14-01 executable; builtins 80 → 82 |
| 2026-12-19 (13-02 unify): Phase 13 complete. Push checkpoint answered "next" → later (Windows CI deferred, as 10-02/10-05). On Windows every `/` of a resolved relative library path becomes `\` (SPEC §15.4 first; joined as written, so `./r.dll` → `<dir>\.\r.dll`); SPEC: the program's folder = build output folder / the run cache for `run`; ext_errors finds its OS and compares exact per-OS texts (one .out); `tests/ffi/build.sh --dll`; the Windows harness builds cstest.dll with the SDK clang and runs extern_dll_search, extern_retry_win, extern_cache_win (fixtures tests/winext/); the spikes item moves to Phase 14 | Phase 13 | First Windows CI run of 11–13 may need a fix round |
| Rename to cstar; milestone order by priority (see ROADMAP.md) | Init | Sets all future work |
| Build the Windows checkout from WSL (`wsl -d Ubuntu-24.04 -- …`); long scratch work goes under `/root` (WSL clears `/tmp` when it idles out) | Phase 1–2 | Every build/test command goes through WSL |
| LF everywhere; test expectations `-text` (byte-exact) | Phase 1 | Never convert line endings; `.out` files are stored exactly |
| One branch per phase, a commit per task; no push without approval (repo is public) | Phase 1 | `main` changes only when you ask |
| Legacy names (`pentest`, `.pen`/`.pent`, `$PENTEST_PATH`, editor `pentest.*`) work until v0.4 | Phase 2 | Removed in 10-01 (2026-12-14), with D-11 |
| Internal names are `cstar_rt.{h,c}`, `cs_`/`CS_`, `namespace cstar`, `__csm<id>_` | Phase 2 | Phase 3 runtime work uses these names |
| When writing the SPEC exposes a bug, SPEC states the intended rule and the bug becomes a known issue (`fvec %` → #10) | Phase 2 | Phase 3 fixes #10 to match SPEC §5.11.9 |
| Human-verify checkpoints are automated by Claude where possible | Phase 2 | Fewer manual steps for you |
| 2026-11-06: no `Co-Authored-By` trailer on commits (removed from history at your request) | Phase 3 | Commit messages carry no Claude attribution |
| 2026-11-06: #9 fixed by widening the codegen ownership proof (non-retaining + terminal reads), runtime unchanged; the writes rule stays strict | Phase 3 | `s = prefix` builders still copy (documented) |
| 2026-11-11 (03-02 plan): #7 is fixed together with the format padding cluster a Python differential found (one CPython-ported layout; code-point width); bool keeps formatting as text (own type) | Phase 3 | format() matches Python on its whole subset; deviations listed in SPEC §5.11.5 |
| 2026-11-11 (03-02 plan): #8 via unlink + `fexecve` of the cache-less binary — no fork, the process model is unchanged | Phase 3 | `run` leaves nothing in `$TMPDIR`; the v0.4 Windows driver needs its own approach |
| 2026-11-11 (03-02 apply): a value that is neither a number nor text (bool, None, collections) formats exactly like its display text, `0` flag included (`format(True, "05")` → `True0`) | Phase 3 | SPEC §5.11.5 item 16 lists every format deviation |
| 2026-11-13 (04-01 checkpoint): publish — fast-forward `main` to the release commit, push `main` + tag `v0.3.0`, check CI; you create the GitHub Release page (no `gh` here) | Phase 4 | `main` on GitHub becomes cstar 0.3.0 |
| 2026-11-17 (05-02 checkpoint): Windows toolchain = llvm-mingw (clang + lld + MinGW-w64 UCRT), cross-building cstar.exe from WSL; first candidate for the Phase 7 bundled compiler | Phase 5 | One clang everywhere; MSVC and zig not used |
| 2026-11-17 (05-01): the driver's OS access goes through `src/platform.h` (POSIX: `platform_posix.cpp`); `run_program` returns an exit code where the process can't be replaced; the run-cache key uses a built-in SHA-256 (no `sha256sum`) | Phase 5 | Windows = one more implementation file; one install requirement fewer |
| 2026-12-18 (13-02 planning, your answer): Windows runs are verified by a checkpoint — Claude cross-builds and checks everything here (no Windows, WSL, Wine or GitHub credentials on this machine), you push phase-13-ffi-extern, the windows-test CI job is the proof; failures are fixed with regression cases and pushed again | Phase 13 | 13-02 has one human-action checkpoint |
| 2026-12-18 (13-01 unify): 13-01 complete. Externs call through typed slots `cs_xp_<cstar name>` (alias, module mangling) bound by C symbol between the argument checks and the text copies; `cs_extern_sym(lib, c_name, line)` (no cstar-name argument: no OSError names it); the names-tried list is a protected GC text; ptr is the immediate CS_PTR in `as.ptr`, never traced; the run-cache key gained `path:` (always) and `libs:` (when present), so every cached program rebuilt once; the harness builds tests/ffi/cstest.c first (run `bash tests/ffi/build.sh` before an ext case alone); 10 M `cos` calls: extern = cfunc | Phase 13 | 13-02 adds the Windows side; ext_errors must become OS-neutral there |
| 2026-12-18 (13-01 planning, your answers): Phase 13 = two plans as ROADMAP (13-01 Linux end to end, the Windows loader written but only cross-compiled; 13-02 Windows parity: test DLL, Windows harness, CI); an OS suffix filters library paths too (`lib/x.so` Linux only, `lib/x.dll` Windows only; SPEC §15.4 sentence); fix the reproduced run-cache bug in 13-01 (the key covers the entry path as given — it is printed in runtime errors — plus resolved relative library paths; every entry rebuilt once). Planned: externs are FuncDecls with an extern-marked CFuncInfo; arguments checked before the library loads; `p.address` = signed bit pattern (`(void*)-1` → -1); test .so built by the harness into git-ignored tests/cases/lib/ffi/ | Phase 13 | 13-01 executable now; Windows suite red on ext cases until 13-02 |
| 2026-12-18 (12-02 unify): Phase 12 complete. Long text copies are protected GC blocks (the handler's protect-depth restore frees them on `cstar_raise`; gc_cfn_text: 200 000 raises, RSS flat); local-header key material only when present (419 keys unchanged); C-body warnings name `.cst` lines and are the program's, a warning in gen.c is a generator bug (CLAUDE.md + code-generation.md); warnings are not replayed on a run-cache hit | Phase 12 | Phase 13 reuses the text/bytes helpers, protected copies, `cs_native_line` and `cstar_raise` |
| 2026-12-16 (12-02 planning, your answers): a brace-balance check in C bodies with the new message `cfunc '<f>' has unbalanced braces in its C body` (SPEC §15.8 first); the run-cache key follows `#include "…"` in local headers recursively. Planned: long text copies are protected GC blocks (no malloc, no scratch list: the handler's protect-depth restore frees them on a `cstar_raise`); `cstar_raise` NULL/unknown class → RuntimeError, NULL message → empty, invalid UTF-8 → U+FFFD; `<p>_len` clash = `duplicate parameter`; the closing `}` gets a `.cst` `#line` | Phase 12 | 12-02 finishes §15.3; only ptr/buffer stay interim |
| 2026-12-16 (12-01 apply): a cfunc is a FuncDecl with a CFuncInfo (empty cstar body); the wrapper reads the call line from the runtime global `cs_native_line`, stored by static call sites and by every dynamic call in `cs_call_push`; cfuncs are kept out of the int-lane twins and the no-raise set (a missed exclusion made `try` miss their errors, found by the first test); a local `cinclude "file.h"` gets a second interim error `local header '<file>' is not supported yet` (12-02 removes it); cinclude dedup is in codegen, not modules.cpp | Phase 12 | 12-02 adds text/bytes conversions and `cstar_raise` to the same wrapper |
| 2026-12-16 (12-01 planning, your answers): Phase 12 is two plans — 12-01 number/bool cfuncs end to end, 12-02 text/bytes, `cstar_raise`, local headers, diagnostics; until their plans land, `text`/`bytes`/`ptr`/`buffer` C types give the interim compile error `C type '<t>' is not supported yet` (SPEC status note) | Phase 12 | 12-01 is executable now |
| 2026-12-16 (11-01 unify): Phase 11 complete. Prototype findings Phase 12 must act on: a heap text copy (≥ 64 B) leaks if a C body calls `cstar_raise` (fix: an unwind-freed scratch list); add `cs_text_from_c`; scope "any gen.c warning is a bug" to generated code once C bodies exist; raw-C lexer capture must keep exact positions for `#line` | Phase 11 | Inputs for 12-01 planning |
| 2026-12-16 (11-01 checkpoint, your answer "approved"): SPEC §15 as drafted — `cfunc`/`cinclude`/`extern` contextual words; buffer little-endian with `_be` variants; libraries load lazily at first call (OSError, retried); Windows searches the program folder + System32 only; no `ptr` arithmetic or `ptr` from int; u64 results above 2⁶³−1 raise; callbacks, structs, variadic functions and threads stay out of 0.5 | Phase 11 | Phases 12–14 implement §15 unchanged (plans 12-01, 13-01, 13-02, 14-01, 14-02) |
| 2026-12-15 (your request): merge to main — local `main` fast-forwarded to phase-10-v04-release 22319e2 (Phase 10 complete, includes the v0.4.0 release commit); the 11-01 plan commit stays on phase-11-interop-design; you push | Phase 10 | GitHub main becomes 0.4.0 once pushed |
| 2026-12-15 (11-01 planning, your answers): v0.5 interop = C-bodied functions with typed parameters (no `c:` blocks touching cstar variables); typed `extern` declarations compiled to C prototypes + dlopen/LoadLibrary typed pointers (no libffi, no runtime loading API); memory access = `buffer` + other-process read/write. No new reserved words (contextual shapes) | Phase 11 | SPEC §15 is written to these; Phases 12–14 implement it |
| 2026-12-15 (10-05 unify): publish checkpoint answered "later" ("next"); GitHub main still 755837f, no tag there. Release = CI `release` job on a pushed v* tag; `make print-version` is the version source; cstar.nsi welcome text no longer says preview | Phase 10 | Push branches + main, wait for green CI, then push v0.4.0 |
| 2026-12-15 (10-05 planning, your answers): a v* tag without SIGNPATH_API_TOKEN is published **unsigned** (not test-signed); branches stay test-signed; release version **0.4.0** (final), published by a CI `release` job only after every test job passes on the tag | Phase 10 | SmartScreen warns on 0.4.0 until SignPath; later tags sign automatically |
| 2026-12-15 (10-04 unify): SignPath checkpoint answered "later" ("continue"); CI signs with the test certificate (`sign-test.sh`) until SIGNPATH_API_TOKEN exists, then SignPath with no code change; SignPath failure fails the job; uninstall.exe, llvm-mingw tools and Linux packages unsigned in v0.4 | Phase 10 | 10-05 must decide: wait for SignPath acceptance or ship v0.4.0 test-signed/unsigned |
| 2026-12-14 (10-04 planning, your choice): code signing through SignPath Foundation (free for OSS; publisher shown "SignPath Foundation"); CI signs with a throwaway test certificate until the secret exists | Phase 10 | You apply at signpath.org and add SIGNPATH_API_TOKEN + two variables |
| 2026-12-14 (10-03 plan approval): NSIS kept for winget (InstallerType nullsoft, Scope user); no MSI/WiX. 10-03 apply: the setup refuses to touch a folder whose cstar.exe/clang.exe/ld.lld.exe is running (write-open test; Retry/Cancel, silent exit 3); upgrade checks use packages rebuilt as `VERSION=0.3.99-upgradetest` (make-packages.sh accepts a mismatched driver only for `-upgradetest`); winget id `cstar.cstar`, manifests 1.9.0 via `make winget` (not in SHA256SUMS) | Phase 10 | 10-05 fills the real URL, publishes and submits to winget-pkgs |
| 2026-12-14 (10-02 apply): Run reads the shell from `vscode.env.shell` (engine ^1.75; unknown → PowerShell on Windows); `src/shell.js`/`src/cli.js` have no vscode dependency; on Windows the default name `cstar` also tries `<InstallDir>\bin\cstar.exe` (HKCU\Software\cstar, via `reg query`) and `%LOCALAPPDATA%\Programs\cstar\bin\cstar.exe`; CSTAR_PATH uses `path.delimiter`. Checkpoint answered "next" → recorded as "later" | Phase 10 | 10-03 must keep writing HKCU\Software\cstar InstallDir |
| 2026-12-14 (10-01 apply): a `.pen`/`.pent` path → exit 2 with `source path must end with '.cst': '<p>'` + `rename it to '<p minus ext>.cst' (the .pen/.pent extensions were removed in cstar 0.4)`; the no-alias check asks `make -n` (a stale build/pentest doesn't fail it); bench runners keep the internal `pen` labels/`compile-pen.txt` so new output lines up with recorded results; `bench/run.sh` gives pentest-m1 `.pen` copies in bench/bin/m1src/ | Phase 10 | One name; recorded bench results untouched |
| 2026-12-12 (09-02): CI job `dist` builds the Linux driver with clang 14 in an ubuntu:22.04 container, then one `make windows sdk dist`; `linux-install` (ubuntu:22.04, debian:12, ubuntu:24.04: the installed `.deb` runs the whole suite) and `windows-install` (Server 2022/2025) test those exact files; `.github/ci-annotate.sh` shared; actions on their Node 24 majors. UNIFY ran 2026-12-13 on the Linux machine (STATE wasn't updated after APPLY on your PC) | Phase 9 | Run 48931696352: all 8 jobs green; Phase 10 only attaches files CI already tested |
| 2026-12-09 (09-01): the Windows harness runs from WSL or natively in Git Bash (uname; wslpath/cygpath); a check that cannot run is SKIP and CI=true fails on any skip; the harness provides `<drive>:\tmp` for the /tmp cases; CI = linux + windows-build (cached llvm-mingw downloads, SDK artifact) + windows-test (windows-2022, Python 3.12); results as public annotations | Phase 9 | Every push is tested on real Windows (run 48360877143: 387/387 + 8/8) |
| 2026-12-08 (your request: pull main, test the Windows build): 08-02 verified on Windows — make windows/sdk warning-free, 387/387 cases; natively (raw command line, variables set in Windows) args()/env() output is byte-identical to tests/argenv/expected.out for `run`, a built .exe and cmd.exe. argenv_utf8 failed only because WSLENV drops empty variables; `tests/argenv/run_windows.ps1` now sets the probe's variables inside Windows → 8/8 | Phase 8 | AC-5 of 08-02 verified; the Windows argenv check tests the real Windows path |
| 2026-12-08 (your request): push everything — phase-5 … phase-8 branches pushed to GitHub; `main` kept at 0.3.0 (your choice) until 0.4.0 or a published preview; `backup/*` stay local | Phase 8 | CI runs on the pushed phase-* branches; the GitHub front page still shows 0.3.0 |
| 2026-12-08 (your request, after Phase 8): merge to main — local `main` fast-forwarded to the phase-8 branch (Phases 5–8, 45 commits), no merge commit; supersedes "keep main at 0.3.0"; pushing stays a separate decision | Phase 8 | `main` = 0.4.0-preview.1 development line incl. args/env (Windows half not yet run) |
| 2026-12-08 (08-02 apply, your approval): this session runs on a plain Ubuntu 24.04 machine (no WSL, no Windows): clang 18 + libcurl dev installed with apt; the Windows code (UTF-16 argv/env in cstar_rt_win.c, -lshell32) and the Windows harness check are written but not compiled or run here — `make windows` / `make test-windows` stay open for the WSL machine | Phase 8 | AC-5 unverified until a Windows run |
| 2026-12-08 (08-02 apply): an imported module's args()/env() call is marked `__csb_<name>` by the linker so the entry's own `env`/`args` can't capture it after flattening (found by testing; regression case imp_args_builtin) | Phase 8 | Shadowing is per module, as §14.3 requires |
| 2026-12-08 (08-02 plan, your choice): `args()` → list of the arguments after the program (no argv[0]); `env(name[, default])` read-only; both are *shadowable* builtins (not reserved), so `*args`/`env = …` keep working | Phase 8 | Builtins 78 → 80; a new SPEC §3.5 name category; no setenv/environ() |
| 2026-12-08 (08-01): SPEC §3.1 — one leading UTF-8 BOM is ignored (positions count after it); a UTF-32/UTF-16 BOM → `<file>: error: source file is UTF-32/UTF-16; save it as UTF-8`; checked in `parse_source` (entry, modules, `check`), the lexer untouched | Phase 8 | PowerShell-written files run or explain themselves; the 0.4.0-preview.1 packages predate it |
| 2026-12-07 (07-02 apply): the packaged Linux driver is built on Ubuntu 22.04 (`tools/dist/linux/build-portable.sh`, a `debootstrap` chroot, clang 14) → glibc 2.34; Ubuntu 24.04's static libstdc++ alone would need 2.38. `make-packages.sh` writes the measured glibc into `Depends` and the README | Phase 7 | Release builds: `sudo build-portable.sh …` then `make dist LINUX_CSTAR=build/jammy/cstar`; CI (Phase 9) should use an ubuntu:22.04 container |
| 2026-12-07 (07-02 apply): `pathedit` takes only an absolute folder path and refuses anything else before opening a key — a mangled test command line had reached the real user PATH (restored at once from the snapshot) | Phase 7 | Installer helpers validate input first; Windows tests snapshot what they touch |
| 2026-11-26 (07-02 plan): preview version `0.4.0-preview.1` (deb `0.4.0~preview.1`); Windows setup = NSIS per-user + a C PATH helper (NSIS strings stop at 1024, PowerShell writes REG_SZ); no personal details in packages ("cstar project") | Phase 7 | `make dist` → dist/; Phase 10 adds signing, winget, perhaps MSI |
| 2026-11-26 (07-02 checkpoint, your choice): install the Windows setup on this PC to test it (per user, HKCU only, PATH backed up and compared byte for byte after uninstall), then uninstall | Phase 7 | The setup gets a real install/use/reinstall/uninstall test here; Windows Sandbox stays off |
| 2026-11-26 (07-01 unify): the driver uses `<exe dir>/../toolchain/bin/clang[.exe]` when present, else `clang` on PATH (SPEC §10, every OS); the compiler's size+mtime keys only the runtime object (empty for PATH clang, so Linux keys are unchanged); `make sdk` → `build-win/sdk/` from `TOOLCHAIN_WIN` (default `~/toolchains/llvm-mingw-win`); the forwarding `tools/wsl-clang.c` is removed; no precompiled runtime object in the SDK | Phase 7 | 07-02 packs `build-win/sdk/` as is; cached programs run even with the toolchain gone |
| 2026-11-26 (07-01 apply, your choice): you want real installers to share, for Windows and Linux — 07-01 is re-planned to bundle llvm-mingw without the zig/TinyCC comparison, and preview installers move from Phase 10 into 07-02 | Phase 7 | Shareable Windows setup + Linux .deb/.tar.gz after 07-02; Phase 10 keeps signing, winget, the release pipeline |
| 2026-11-24 (06-02 apply, your approval): fix the Linux `http_post(url, None)` bug the http_local test found — libcurl sent the program's stdin as the body (and its own form Content-Type); now an empty body and no Content-Type unless the caller gives one, as on Windows (a deliberate exception to the plan's "don't change the Linux client" boundary) | Phase 6 | No stdin leak or terminal hang; Linux == Windows for every HTTP call in the test |
| 2026-11-18 (06-02 checkpoint): HTTP on Windows = WinHTTP (built into Windows, nothing shipped, TLS/certs/proxy from Windows); Linux keeps libcurl; connection-error texts differ by OS (documented, not normalised) | Phase 6 | The SDK installer carries no HTTP/TLS libraries; programs link winhttp (a system DLL) |
| 2026-11-18 (06-01 apply): the runtime's OS calls go through `cs_os_*` (POSIX in `cstar_rt.c`, Windows in `cstar_rt_win.c`, included last); cstar spells nan/inf itself; `input()` strips `\r\n` on every OS (matches Python on Windows only — SPEC §5.11.5 item 17); on Windows the compiler gets a NUL stdin and `setjmp` skips SEH unwinding; the behaviour-choice checkpoint was not needed (no libm or error-classification difference in the suite) | Phase 6 | Programs run on Windows byte-identically; `make test-windows` (test-only forwarding `clang.exe`) is the Windows gate until Phase 9 |
| 2026-11-17 (05-02 apply): `platform_win.cpp` keeps Windows output byte-identical (binary streams, UTF-8 args/console, errno-mapped messages); `run_program` → `bool` + exit code (Windows codes can be negative as `int`); `clang` searched in `PATH` entries only; `make windows` cross-builds `build-win/cstar.exe` (static, 8 MiB stack); runtime-object match via cpuid fingerprint | Phase 5 | Phase 6 ports the runtime against a working Windows driver; test Windows builds from WSL via interop (`.bat` through `/mnt/c/Windows/System32/cmd.exe` for env/PATH) |

Full decision log: PROJECT.md → Key Decisions.

### Deferred Issues

| Issue | Origin | Effort | Revisit |
|-------|--------|--------|---------|
| D-10: keep the real-VS-Code end-to-end test (45 checks) in the repo as a local-only check | 02-03 | S | Optional; any editor plan |
| D-13: format error parity — cstar accepts a sign/`=`/`,` on text specs and a sign on `c` (Python raises), and rejects `,` with `e`/`g`/`%` (Python allows); documented as SPEC §5.11.5 item 16 (with bool/None-as-text and the shorter malformed-spec messages) | 03-02 | S | When convenient (decide: match Python or keep) |
| D-12: the membership TypeError names the retired `->` operator (`unsupported operand types for ->: …`); normative in m2a/m2b + 7 test expectations — changing it to `in` means contract + SPEC + tests together | 02-05 | S | When convenient (a deliberate wording decision) |
| Auto-GPU float policy; "freely code in app" meaning (memory-access scope settled in SPEC §15, 2026-12-16) | Init | S | v0.8 / v0.4 planning |
| Push main and phase-11 … phase-14 (main now carries Phases 11–14) and get every CI job green: windows-test runs every cfn_/ext_/ptr_/buffer/proc_ case, extern_dll_search, extern_retry_win, extern_cache_win and procmem_other_win/denied_win (pid 4)/gone_win (likely failure points: bash calling the SDK's clang.exe; the canonical folder in extern_retry_win; PATH reaching the bare .exe; GetProcessHandleCount bound in gc_proc_handles; the read-only-page line of proc_errors). Fix failures with regression cases | 12-01 … 14-02 | S (you push) | Next session with GitHub credentials |
| Known issues 11 (repr/ascii of fvec/ivec is empty) and 12 (unused `cs_ng_ok_<g>` under -Wall), both pre-existing, found in 14-01 | 14-01 | S | Any runtime/codegen plan |
| The native-int lane can emit `cs_nl_<v>`/`cs_nl_ok_<v>` that are set but never read (`-Wunused-but-set-variable` under `-Wall -Wextra`, e.g. `for i in range(n)` whose body never reads `i`); the 12-02 driver emits the same; the driver doesn't pass `-Wall`, so no user sees it | 13-01 | S | Any codegen plan |
| Windows paths over 260 characters need `\\?\` or a long-path manifest; `clang` is found as `clang.exe` only (no `.cmd`/`.bat` wrappers). (The narrow-path `gen.c` write was fixed in 06-01; the setup refuses install folders over 150 characters since 07-02, the SDK's longest path being 80.) | 05-02 | S | Phase 10 |
| lintian on the `.deb`: `malformed-contact` (no e-mail by choice), `no-changelog`, `no-manual-page` | 07-02 | S | Phase 10 |
| Windows speed: allocation-heavy code runs ~3× slower than Linux (UCRT malloc vs glibc; 1M small lists 81 ms vs 28 ms; 07-01 benchmark 125 vs 45 ms; arithmetic equal). Candidates: a bundled allocator (e.g. mimalloc) or a runtime arena | 06-01 | M | A later speed phase |
| gen.py writes M1 syntax (`function`) but the checked-in M1 cases are current syntax, so `bench/run.sh` rewrites 7 tracked files; `bench/tools/pentest-m1` is stored 100644 (not executable) | 10-01 | S | Any bench plan |
| 10-04 checkpoint: SignPath Foundation application + project (`exes`, `setup` configs; test/release policies) + secret SIGNPATH_API_TOKEN, variables SIGNPATH_ORGANIZATION_ID/SIGNPATH_PROJECT_SLUG (steps: docs/development/code-signing.md) — answered "later"; 0.4.0 ships unsigned | 10-04 | S (you) | Before the first signed release (0.4.x/0.5) |
| Signing uninstall.exe (NSIS `!uninstfinalize`, a third round) | 10-04 | S | After v0.4.0 |
| Publish v0.4.0: `git push origin phase-9-windows-ci phase-10-v04-release`, fast-forward + push `main`, green CI, then `git push origin v0.4.0`; verify assets vs SHA256SUMS; optional winget-pkgs PR. If CI fails before the tag is pushed, fix and move the tag | 10-05 | S (you) | Next session with GitHub credentials (2026-12-15: `git push` here failed — no credentials) |
| CI for 10-01 … 10-05 (all jobs; also the signing rounds, the `signatures` check, the tag check and the release job; never run yet: the Run command in pwsh/powershell/cmd/Git Bash, `extension_finds_cli`, the four Windows upgrade checks, `winget validate` on windows-2025, which may need winget installed) and `make windows`: need the branch pushed | 10-01–10-03 | S | When GitHub credentials are on this machine |
| 10-02 checkpoint: ▶ Run (PowerShell terminal) and squiggles in real VS Code on Windows with no settings — answered "later" | 10-02 | S | Next session on the Windows PC |
| v0.4 open choices (`cstar.exe` built with llvm-mingw — 05-02; HTTP = WinHTTP — 06-02; bundled compiler = trimmed llvm-mingw, 74 MB zipped — 07-01; setup = NSIS, also for winget — 07-02/10-03): an embedded precompiled Windows runtime object (first run 1.6 s today); code signing | v0.4 create | M | Phase 10 |

### Blockers/Concerns

- v0.4.0 is not published: nothing since 10-01 is on GitHub (no credentials on this machine). Publishing is the
  push sequence under Deferred Issues; CI then creates the release. The `0.4.0-preview.1` preview is superseded and
  will not be published; `dist/` now holds locally built 0.4.0 files (unsigned; the published ones come from CI).
- The GitHub Release page for `v0.3.0` is yours to create (no `gh` here); notes in the scratchpad
  (`p0401/release-notes-v0.3.0.md`).
- `backup/phase-1-dev-environment` and `backup/phase-2-rename` (pre-rewrite history with the removed co-author
  trailers) stay local only — never pushed — and wait for your yes to delete.

### Git State

Last commit: the Phase 14 transition commit (14-02: 25fb2fe plan, 340ea3c, a509449, 28b8572, 8d79443, 09e87c4; local only). Before: the 14-01 UNIFY commit (14-01: 4a81687 plan, eeedcdb, c9fc3ce, 20a5bf3, 859c180; local only). Before: the Phase 13 transition commit (13-02: 321264d plan, c378f4a, 5b85bbf, 43de19c; local only). Before: the 13-01 UNIFY commit (13-01: d6a3a25 plan, 88732af, 6095a8b, 1b8286f, 1953a9a; local only). Before: 4fec3c4, the Phase 12 transition commit (12-02: a05ea6e plan, a81665c, 7a29510, 0215bc4, 67f48b2; local only). Before: the 12-01 UNIFY commit (12-01: 69447f4 plan, 460ba65, 2af2156, 3652a3a, 3b27edb; local only). Before: the Phase 11 transition commit (11-01: cda0356 plan, 27dbb85, 3862b8b, 8183150, ce100f1; local only). Before: the Phase 10 transition commit (10-05: e2282a3 plan, cdfde78, 46e3ec0, 2c5a001 = tag v0.4.0, f2f628d; local only). Before: the 10-04 UNIFY commit (10-04: 5424d2d plan, ebb05d5, 26de366, d7d5d5b, fcb0556; local only). Before: the 10-03 UNIFY commit (10-03: 507dd1a plan, 481021d, 8f6f311, a1725fa; local only). Before: the 10-02 UNIFY commit (10-02: ca8e85a plan, 5beb4b4, 9744ad8; local only). Before: the 10-01 UNIFY commit (10-01: 1fef791 plan, 38718e9, 40aae50, 69cf973, 9dc3e7c; local only). Before: the Phase 8 transition commit (08-02: ff3ead0 plan, aef45fe, 51459de, fd4d2f4, 9ccdec4); before it the 08-01 UNIFY commit (08-01: 3bf1786 plan, eeacf48, d874eeb); before it, the 07-02 UNIFY / Phase 7 transition commit (07-02: 75ab122 plan, 58121a9, 4674535, a20dad1, 98302e4; 07-01: 0711aff plan, d76fa5b re-plan, 7fe2904, 5c5822b, 0bd9249, 0e3062c); release commit d31f120
Branch: phase-14-memory (from phase-13-ffi-extern b0f52ca; local only) — Phase 14 complete
main — fast-forwarded locally to phase-14-memory on 2026-12-19 (your request; no merge commit), including the Phase 14 transition commit; main = phase-14-memory. On GitHub main is still 755837f
phase-13-ffi-extern: Phase 13 complete at b0f52ca (local only) — ready to push (carries Phases 11–12)
phase-12-c-functions: Phase 12 complete at 0a60ef3 (12-01 + 12-02; local only)
phase-11-interop-design: Phase 11 complete at db1afb9 (local only)
phase-10-v04-release: Phase 10 complete at 22319e2; tag v0.4.0 → 2c5a001 (both local only)
(earlier: main fast-forwarded to phase-10-v04-release 22319e2 on 2026-12-15.) You push: `git push origin main phase-9-windows-ci phase-10-v04-release phase-11-interop-design phase-12-c-functions phase-13-ffi-extern phase-14-memory`, then after green CI `git push origin v0.4.0`
phase-9-windows-ci: Phase 9 complete at 7100b83 (transition commit local only)
phase-8-program-arguments: from phase-7-bundled-compiler ff555fc; on GitHub at a1c5bb4 (08-01); the 08-02 commits reached GitHub through main
phase-7-bundled-compiler: from phase-6-portable-runtime ff0c682; Phase 7 complete; pushed 2026-12-08 (ff555fc)
phase-6-portable-runtime: from phase-5-platform-layer e10a019; Phase 6 complete; pushed 2026-12-08 (ff0c682)
phase-5-platform-layer: from main 869de6e (your install guide 93bee3d + its rename/link fix); Phase 5 complete; pushed 2026-12-08 (e10a019)
Pushed branches: main, phase-1-dev-environment … phase-8-program-arguments (backup/* stay local, never pushed)
Tag: v0.3.0 (annotated) → d31f120, on GitHub; CI run 43374607457 on main: success
Feature branches merged: phases 1–4 reach main by fast-forward (no merge commits)

## Session Continuity

Last session: 2026-12-20
Stopped at: Plan 15-01 created
Next action: Review and approve plan, then run /paul:apply .paul/phases/15-json/15-01-PLAN.md
Resume file: .paul/phases/15-json/15-01-PLAN.md

---
*STATE.md — Updated after every significant action*
