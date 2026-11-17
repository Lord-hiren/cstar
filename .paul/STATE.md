---
description: "cstar — current position and accumulated context"
type: ProjectState
about: "cstar"
---

# Project State

## Project Reference

See: .paul/PROJECT.md (updated 2026-11-17 — v0.4 created)

**Core value:** Write code as freely as JavaScript or Python and get speed that matches or beats C, on Windows and Linux.
**Current focus:** v0.4 Cross-platform SDK — a native Windows SDK anyone can install (Phase 5: platform layer)

## Current Position

Milestone: v0.4 Cross-platform SDK (v0.4.0)
Phase: 5 of 10 — 1st of 6 in v0.4 (Platform layer in the driver) — In progress
Plan: 05-01 complete (1 of 2 in Phase 5)
Status: Loop complete; ready to plan 05-02
Last activity: 2026-11-17 — Unified 05-01 (platform layer, built-in SHA-256; A/B 368/368; 382/0)

Progress:
- v0.3 cstar Foundation: [██████████] 100% ✓ (released as 0.3.0)
- v0.4 Cross-platform SDK: [░░░░░░░░░░] 0% (0 of 6 phases; 1 plan done)
- Phase 5: [█████░░░░░] 50% (1 of 2 plans)

## Loop Position

Current loop state:
```
PLAN ──▶ APPLY ──▶ UNIFY
  ✓        ✓        ✓     [Loop complete - ready for next PLAN (05-02)]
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
| 2026-11-17 (05-01): the driver's OS access goes through `src/platform.h` (POSIX: `platform_posix.cpp`); `run_program` returns an exit code where the process can't be replaced; the run-cache key uses a built-in SHA-256 (no `sha256sum`) | Phase 5 | Windows = one more implementation file; one install requirement fewer |

Full decision log: PROJECT.md → Key Decisions.

### Deferred Issues

| Issue | Origin | Effort | Revisit |
|-------|--------|--------|---------|
| D-10: keep the real-VS-Code end-to-end test (45 checks) in the repo as a local-only check | 02-03 | S | Optional; any editor plan |
| D-11: benchmark tooling (tools/hpcbench, bench/ runners, generators and workloads) still uses `.pen` and `build/pentest` (both work until v0.4) | 02-04/02-05 | S | Before the v0.4 legacy removal |
| D-13: format error parity — cstar accepts a sign/`=`/`,` on text specs and a sign on `c` (Python raises), and rejects `,` with `e`/`g`/`%` (Python allows); documented as SPEC §5.11.5 item 16 (with bool/None-as-text and the shorter malformed-spec messages) | 03-02 | S | When convenient (decide: match Python or keep) |
| D-12: the membership TypeError names the retired `->` operator (`unsupported operand types for ->: …`); normative in m2a/m2b + 7 test expectations — changing it to `in` means contract + SPEC + tests together | 02-05 | S | When convenient (a deliberate wording decision) |
| Auto-GPU float policy; memory-access scope; "freely code in app" meaning | Init | S | v0.8 / v0.5 / v0.4 planning |
| For 05-02: `$CSTAR_PATH`/`$PENTEST_PATH` split on `:` and `modules.cpp` path helpers assume `/` (Windows: `;`, `\`, drive letters) | 05-01 | S | 05-02 |
| v0.4 open choices (survey 2026-11-17: this PC has VS 2022/MSVC + Windows SDK, no Windows clang; MSVC can't compile the runtime's vector extensions and isn't redistributable → leaning clang + MinGW-w64/UCRT via llvm-mingw, decided at a 05-02 checkpoint): how `cstar.exe` is built; WinHTTP vs libcurl; the bundled compiler (TinyCC lacks the SIMD vector extensions; clang / `zig cc`); WiX vs Inno; code signing | v0.4 create | M | Phases 5, 6, 7, 10 (research in each plan) |

### Blockers/Concerns

- The GitHub Release page for `v0.3.0` is yours to create (no `gh` here); notes in the scratchpad
  (`p0401/release-notes-v0.3.0.md`).
- `backup/phase-1-dev-environment` and `backup/phase-2-rename` (pre-rewrite history with the removed co-author
  trailers) stay local only — never pushed — and wait for your yes to delete.

### Git State

Last commit: the 05-01 UNIFY commit (05-01: 8195d88 plan, 894c9e7, c6fba12, 8550bda); release commit d31f120
Branch: phase-5-platform-layer (from main 869de6e — your install guide 93bee3d + its rename/link fix; local only)
main: the same commit, local and GitHub (6c82d72 → d31f120 on 2026-11-13; metadata commits pushed 2026-11-17 at your request)
Pushed branches: main, phase-1-dev-environment, phase-2-rename, phase-3-known-issues, phase-4-release (backup/* stay local)
Tag: v0.3.0 (annotated) → d31f120, on GitHub; CI run 43374607457 on main: success
Feature branches merged: phases 1–4 reach main by fast-forward (no merge commits)

## Session Continuity

Last session: 2026-11-17
Stopped at: Plan 05-01 unified
Next action: /paul:plan for 05-02 (Windows toolchain decision, cpuid fingerprint, platform_win.cpp, native cstar.exe)
Resume file: .paul/phases/05-platform-layer/05-01-SUMMARY.md

---
*STATE.md — Updated after every significant action*
