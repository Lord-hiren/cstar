---
description: "cstar — current position and accumulated context"
type: ProjectState
about: "cstar"
---

# Project State

## Project Reference

See: .paul/PROJECT.md (updated 2026-11-24 — after Phase 6)

**Core value:** Write code as freely as JavaScript or Python and get speed that matches or beats C, on Windows and Linux.
**Current focus:** v0.4 Cross-platform SDK — a native Windows SDK anyone can install (Phase 7: bundled C compiler)

## Current Position

Milestone: v0.4 Cross-platform SDK (v0.4.0)
Phase: 7 of 10 — 3rd of 6 in v0.4 (Bundled C compiler and preview installers) — In progress
Plan: 07-01 complete (the Windows SDK folder with its own compiler); 07-02 = preview installers for Windows and Linux, not planned yet
Status: Loop closed for 07-01, ready to PLAN 07-02
Last activity: 2026-11-26 — UNIFY 07-01: build-win/sdk/ (cstar.exe + trimmed llvm-mingw, 74 MB zipped) passes 369/369 with nothing on PATH

Progress:
- v0.3 cstar Foundation: [██████████] 100% ✓ (released as 0.3.0)
- v0.4 Cross-platform SDK: [███░░░░░░░] 33% (2 of 6 phases; 5 plans done)
- Phase 7: [█████░░░░░] 50% (1 of 2 plans)

## Loop Position

Current loop state:
```
PLAN ──▶ APPLY ──▶ UNIFY
  ✓        ✓        ✓     [Loop complete - ready for next PLAN (07-02)]
```

## Accumulated Context

### Decisions

| Decision | Phase | Impact |
|----------|-------|--------|
| Rename to cstar; milestone order by priority (see ROADMAP.md) | Init | Sets all future work |
| Build the Windows checkout from WSL (`wsl -d Ubuntu-24.04 -- …`); long scratch work goes under `/root` (WSL clears `/tmp` when it idles out) | Phase 1–2 | Every build/test command goes through WSL |
| LF everywhere; test expectations `-text` (byte-exact) | Phase 1 | Never convert line endings; `.out` files are stored exactly |
| One branch per phase, a commit per task; no push without approval (repo is public) | Phase 1 | `main` changes only when you ask |
| Legacy names (`pentest`, `.pen`/`.pent`, `$PENTEST_PATH`, editor `pentest.*`) work until v0.4 | Phase 2 | Remove them in v0.4, together with D-11 |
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
| D-11: benchmark tooling (tools/hpcbench, bench/ runners, generators and workloads) still uses `.pen` and `build/pentest` (both work until v0.4) | 02-04/02-05 | S | Before the v0.4 legacy removal |
| D-13: format error parity — cstar accepts a sign/`=`/`,` on text specs and a sign on `c` (Python raises), and rejects `,` with `e`/`g`/`%` (Python allows); documented as SPEC §5.11.5 item 16 (with bool/None-as-text and the shorter malformed-spec messages) | 03-02 | S | When convenient (decide: match Python or keep) |
| D-12: the membership TypeError names the retired `->` operator (`unsupported operand types for ->: …`); normative in m2a/m2b + 7 test expectations — changing it to `in` means contract + SPEC + tests together | 02-05 | S | When convenient (a deliberate wording decision) |
| Auto-GPU float policy; memory-access scope; "freely code in app" meaning | Init | S | v0.8 / v0.5 / v0.4 planning |
| Windows paths over 260 characters need `\\?\` or a long-path manifest; `clang` is found as `clang.exe` only (no `.cmd`/`.bat` wrappers). (The narrow-path `gen.c` write was fixed in 06-01.) | 05-02 | S | 07-02 (an installer path can be long) or Phase 10 |
| Windows speed: allocation-heavy code runs ~3× slower than Linux (UCRT malloc vs glibc; 1M small lists 81 ms vs 28 ms; 07-01 benchmark 125 vs 45 ms; arithmetic equal). Candidates: a bundled allocator (e.g. mimalloc) or a runtime arena | 06-01 | M | A later speed phase |
| v0.4 open choices (`cstar.exe` built with llvm-mingw — 05-02; HTTP = WinHTTP — 06-02; bundled compiler = trimmed llvm-mingw, 74 MB zipped — 07-01): the installer tool (07-02); an embedded precompiled Windows runtime object (first run 1.5 s today); code signing | v0.4 create | M | 07-02, Phase 10 |
| Phase 9 CI must fetch (and should cache) the 191 MB llvm-mingw Windows zip for `make sdk` / `make test-windows` | 07-01 | S | Phase 9 |
| Windows CI must provide `python3` (`make test` runs the `http_local` server) | 06-02 | S | Phase 9 |

### Blockers/Concerns

- The GitHub Release page for `v0.3.0` is yours to create (no `gh` here); notes in the scratchpad
  (`p0401/release-notes-v0.3.0.md`).
- `backup/phase-1-dev-environment` and `backup/phase-2-rename` (pre-rewrite history with the removed co-author
  trailers) stay local only — never pushed — and wait for your yes to delete.

### Git State

Last commit: the 07-01 UNIFY commit (07-01: 0711aff plan, d76fa5b re-plan, 7fe2904, 5c5822b, 0bd9249); release commit d31f120
Branch: phase-7-bundled-compiler (from phase-6-portable-runtime ff0c682; local only)
phase-6-portable-runtime: from phase-5-platform-layer e10a019; Phase 6 complete, local only — not pushed
phase-5-platform-layer: from main 869de6e (your install guide 93bee3d + its rename/link fix); Phase 5 complete, local only — not pushed
main: the same commit, local and GitHub (6c82d72 → d31f120 on 2026-11-13; metadata commits pushed 2026-11-17 at your request)
Pushed branches: main, phase-1-dev-environment, phase-2-rename, phase-3-known-issues, phase-4-release (backup/* stay local)
Tag: v0.3.0 (annotated) → d31f120, on GitHub; CI run 43374607457 on main: success
Feature branches merged: phases 1–4 reach main by fast-forward (no merge commits)

## Session Continuity

Last session: 2026-11-26
Stopped at: 07-01 loop closed (SUMMARY written); Phase 7 continues with 07-02
Next action: /paul:plan 07-02 — preview installers (Windows setup built from WSL; Linux .deb + .tar.gz with install.sh; a preview version name; ask before installing on this PC)
Resume file: .paul/phases/07-bundled-compiler/07-01-SUMMARY.md

---
*STATE.md — Updated after every significant action*
