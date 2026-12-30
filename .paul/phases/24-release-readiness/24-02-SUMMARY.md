---
phase: 24-release-readiness
plan: 02
subsystem: release
tags: [milestones, records, ci, release-candidate, clang, avx10]

requires:
  - phase: 24-release-readiness (24-01)
    provides: cstar 0.7.0 in the tree, every local gate green
provides:
  - v0.4, v0.5 and v0.6 closed in MILESTONES.md, with archives
  - the release candidate 24667bf, green in every CI job (run 52678906223)
  - generated_c_warnings that holds on CPUs with AVX10 (Intel Xeon 6)
affects: [25-publish-0-7-0]

tech-stack:
  added: []
  patterns:
    - "A harness check that calls clang itself uses the driver's flags (kClangFlags)"

key-files:
  created:
    - .paul/milestones/v0.4.0-ROADMAP.md
    - .paul/milestones/v0.5.0-ROADMAP.md
    - .paul/milestones/v0.6.0-ROADMAP.md
  modified:
    - .paul/MILESTONES.md
    - .paul/ROADMAP.md
    - .paul/PROJECT.md
    - .paul/STATE.md
    - CLAUDE.md
    - tests/run_tests.sh

key-decisions:
  - "Push both refs (your answer 1): phase-24-release-readiness new, phase-20-package-manifest fast-forwarded"
  - "The harness fix was pushed with your approval ('next'); no CHANGELOG entry, since the check never shipped in a release"

patterns-established:
  - "A check of generated C also runs as on an AVX10 CPU wherever the local clang can print that warning"

duration: ~60min
started: 2026-12-30T03:47:03Z
completed: 2026-12-30T04:44:25Z
description: "v0.4, v0.5 and v0.6 closed in the records; the release candidate 24667bf green in all 8 CI jobs, after fixing a harness check that failed on Intel Xeon 6 runners"
type: Summary
about: "cstar"
---

# Phase 24 Plan 02: Records closed, release candidate green — Summary

**v0.4, v0.5 and v0.6 are closed in the records. The release candidate `24667bf` is on GitHub and green in all 8 CI
jobs. Before that, a harness check was fixed: it had failed on Intel Xeon 6 runners and could have stopped the
`v0.7.0` tag's release job.**

## Performance

| Metric | Value |
|--------|-------|
| Duration | ~60 min (plan to unify) |
| Started | 2026-12-30T03:47:03Z |
| Completed | 2026-12-30T04:44:25Z |
| Tasks | 3 of 3 (1 auto, 1 decision checkpoint, 1 auto) |
| Files modified | 9 (3 created) |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: v0.4, v0.5 and v0.6 closed in MILESTONES.md | Pass | 5 table rows and 5 entries in the v0.3 format. Every number comes from git (`rev-list`, `diff --shortstat`, `ls-tree`), a phase summary or a recorded CI run. Each entry says it ships in 0.7.0. v0.4 says 0.4.0 was tagged, never published, and that the tag stays. |
| AC-2: The other records agree | Pass | ROADMAP: rows 2–4 Complete, no "pending" left; the moved text sits in three archives (each with its phases and links to its plan summaries). 47 relative links, 0 broken. PROJECT: Version 0.7.0, Active = Release 0.7.0 only, v0.4–v0.6 under Validated. STATE: Progress lines closed. CLAUDE.md: "removed in 0.7.0". 0 CR bytes. `check_docs --links` 455/0. |
| AC-3: The release candidate is green in CI | Pass | Run 52675829106 on 20ea397: 8/8. After the fix, run 52678906223 on 24667bf: 8/8, release skipped. See the job details below. |
| AC-4: Nothing leaves without your yes | Pass | Two pushes, each after your approval ("1", then "next"), fast-forward only. No tag; main stays 5e69408; v0.3.0, v0.4.0 and backup/* untouched. No trailer in any commit. |

CI run 52678906223 on 24667bf, job by job:
- **linux:** green.
- **dist:**
  - the Linux driver was built on Ubuntu 22.04 with no warnings, and so were the SDK and every package;
  - the package check passed `sha256sum -c` and the `.deb`'s `libc6 (>= 2.34)`;
  - both test-certificate signing rounds and the winget step ran.
- **windows-test:** 530/0 cases, 38/0 end-to-end, the Run command 4/0.
- **linux-install:** 587/0 + 9/0 on Ubuntu 22.04 (clang 14), Debian 12 (clang 14) and Ubuntu 24.04 (clang 18).
- **windows-install:** 16/0 on Server 2022 and 2025.

## Accomplishments

- **Release 0.7.0's second "done when" is met:** v0.4, v0.5 and v0.6 are closed in MILESTONES.md, with stats
  traced to git, the summaries and CI. Their roadmap text is archived verbatim.
- **PROJECT.md no longer says what stopped being true.** These are gone:
  - "0.4.0 … published when you push the tag";
  - v0.4/v0.5 under Active;
  - nine "Windows pending" / "not run" notes. Each now names the CI run that settled it.
- **The candidate Phase 25 will tag has passed every CI job:** `24667bf`, including the two checks no local gate
  can run (the portable driver and the glibc 2.34 dependency).
- **A CPU-dependent failure is fixed before it could hit the tag.** `generated_c_warnings` failed whenever a runner
  had an Intel Xeon 6 CPU. It now uses the driver's flags, and it fails on every machine if the flags go missing.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Plan | `c7bf402` | docs | 24-02 plan, state |
| Task 1: Close v0.4, v0.5 and v0.6 in the records | `20ea397` | docs | MILESTONES entries, three archives, ROADMAP/PROJECT/STATE, CLAUDE.md |
| Task 2: Push decision | — | checkpoint | push-both (your "1") |
| Task 3: Push and watch CI | `24667bf` | fix | the harness fix (below); pushed with your "next" |

Plan metadata: the unify/transition commit (this SUMMARY, STATE, ROADMAP, PROJECT, paul.toml, ledger).

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `.paul/MILESTONES.md` | Modified | v0.4, v0.5, v0.6 rows and entries; a dated note in the v0.7 entry |
| `.paul/milestones/v0.4.0-ROADMAP.md` | Created | v0.4 record and Phase Details 5–10, verbatim; 15 summary links |
| `.paul/milestones/v0.5.0-ROADMAP.md` | Created | v0.5 section, verbatim; 7 summary links |
| `.paul/milestones/v0.6.0-ROADMAP.md` | Created | v0.6 record and section, verbatim; 14 summary links |
| `.paul/ROADMAP.md` | Modified | 221 lines instead of 375; v0.4–v0.6 and the archived v0.7 section moved out; collapsed rows; a stale backlog note |
| `.paul/PROJECT.md` | Modified | Version, Status, Validated/Active/Planned, install metric, stale Windows notes |
| `.paul/STATE.md` | Modified | Progress lines, the CI-for-10-01…10-05 row, decisions, position, git state |
| `CLAUDE.md` | Modified | Vocabulary: legacy names "removed in 0.7.0" |
| `tests/run_tests.sh` | Modified | `generated_c_warnings`: the driver's `-Wno-` flags and an AVX10 mode |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| push-both (your "1") | GitHub then matches every local branch of the milestone | Pushing phase-20 also started a second CI run, and that run found the bug |
| Fix the harness before the tag, and push it (your "next") | The tag's run picks a runner at random; one with AVX10 would fail linux-install and skip the release | The candidate is 24667bf, not 20ea397 |
| No CHANGELOG entry for the harness fix | The check came with known issue 12 (2026-12-27) and was never in a release, so users see no change | If you want one, it goes into `[0.7.0]` → Fixed (Phase 25 re-dates that section anyway) |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 1 | A real CI bug, fixed with a regression check (plan Task 3 step 4) |
| Scope additions | 2 | Small and in the records' spirit, below |
| Deferred | 0 | — |

**Total impact:** one necessary fix, and the records are truer than the plan asked for. No product code changed.

### Auto-fixed Issues

**1. Test harness: `generated_c_warnings` failed on CPUs with AVX10**
- **Found during:** Task 3, in the side run 52675855650 on 24afd53 (started by the phase-20 push): linux-install
  ubuntu:24.04 586/1.
- **Issue:** the check calls clang itself with `-std=gnu11 -Wall -march=native` but without the driver's
  `-Wno-unknown-warning-option -Wno-invalid-feature-combination` (kClangFlags since d6508d4, SPEC §10). On an
  Intel Xeon 6 runner, clang 18 warns `invalid feature combination: +avx10.1-256` about the host CPU, and the
  check took that for a warning about gen.c. The same warning caused the v0.4.0 tag's red build.
- **Fix:** the check uses the driver's flags. As a regression, wherever the local clang can print the warning, each
  file is also checked with `-mavx512f -mavx10.1-256` (the shim flags of `clang_avx10_quiet`).
- **Files:** `tests/run_tests.sh`
- **Verification:**
  - With the old flags, the AVX10 mode failed here exactly as CI did (586/1, same text). With the fix,
    `CI=true make test` is 587/0.
  - A real `-Wall` warning (unused variable) is still reported on a plain and on an AVX10 host.
  - CI on 24667bf: 587/0 on clang 14 (the AVX10 mode is skipped there) and on clang 18.
- **Commit:** `24667bf`

### Scope additions

- **PROJECT.md:** nine stale notes in Validated ("Windows runs pending", "CI run pending your push",
  "Windows not run", "awaits its first make test-windows", "publishing pending your push") now name the run that
  settled them. Also the ROADMAP backlog line "may be pulled into v0.6" and the v0.7 row's "released with 0.7.0",
  which said 0.7.0 was already released.
- **STATE.md:** two decision rows (the two pushes).

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| The first push from WSL hung: WSL's git has no credential helper, so it waited on a hidden password prompt | Stopped it (nothing had been sent) and pushed from Git Bash, which uses Git Credential Manager |
| `v0.4.0` was thought to point at 2c5a001 (STATE named both) | `git rev-parse v0.4.0^{}` = 96bd795, which includes the v0.5 work; recorded so in MILESTONES |

## Next Phase Readiness

**Ready:**
- Phase 25 can tag `24667bf`, or the transition commit after it if that is pushed first. Every CI job passed on it,
  and `make print-version` is 0.7.0.
- The CHANGELOG has `[0.7.0] — 2026-12-29` and an empty `[Unreleased]`.

**Concerns:**
- The CHANGELOG date must become the tag day (it is 2026-12-30 now).
- The tag's CI must pass again, because a tag run builds everything anew. The AVX10 path is now covered. Other
  runner differences cannot be ruled out.
- The tag run is the first with no signing at all, and the first run of the tag check and the release job. Both
  have never run (10-05).

**Blockers:**
- None. Pushing the tag and fast-forwarding `main` wait on your approval in Phase 25.

---
*Phase: 24-release-readiness, Plan: 02*
*Completed: 2026-12-30*
