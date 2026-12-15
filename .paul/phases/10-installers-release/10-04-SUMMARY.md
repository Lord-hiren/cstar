---
phase: 10-installers-release
plan: 04
subsystem: packaging
tags: [code-signing, signpath, osslsigncode, authenticode, nsis, ci]

requires:
  - phase: 10-installers-release
    provides: 10-03's dist job order, make winget, the older (unsigned) upgrade packages
provides:
  - a two-round signing order (cstar.exe + pathedit.exe → make dist → setup → make sums → make winget)
  - tools/dist/windows/sign-test.sh (throwaway test CA; key / sign / verify; refuses non-PE files)
  - CI that signs through SignPath when SIGNPATH_API_TOKEN exists, else with the test certificate
  - the windows-install `signatures` check (-ExpectSigner)
  - the code-signing policy SignPath Foundation requires (README + docs/development/code-signing.md)
affects: [10-05 release (release-signing policy on v* tags; the signed setup is what gets published and hashed for winget)]

key-files:
  created: [tools/dist/windows/sign-test.sh, docs/development/code-signing.md]
  modified: [Makefile, .github/workflows/ci.yml, tests/dist/test_windows_setup.ps1, README.md, docs/development/building-and-testing.md, docs/README.md, "Installing guide.md", CHANGELOG.md, CLAUDE.md]

key-decisions:
  - "SignPath and test paths are mutually exclusive by the secret's presence; a SignPath failure fails the job (no unsigned fallback)"
  - "Signed files keep their mtime so make dist does not rebuild them"
  - "Not signed in v0.4: the bundled llvm-mingw binaries (upstream), uninstall.exe (needs !uninstfinalize + a third round), the Linux packages"
  - "Checkpoint answered \"later\" (user said \"continue\", as \"next\" was read in 10-02)"

duration: ~1 session (2026-12-14 apply, 2026-12-15 gates + unify)
completed: 2026-12-15
description: "Windows binaries are signed in two rounds (exes before packing, then the setup) with checksums and the winget hash computed afterwards — through SignPath Foundation once your secrets exist, through a throwaway test certificate until then"
type: Summary
about: "cstar"
---

# Phase 10 Plan 04: Code signing Summary

**CI now signs `cstar.exe` and `pathedit.exe` before they are packed, then the setup itself, and hashes only the
signed files. It uses a throwaway test certificate today and switches to SignPath Foundation, with no code change,
when you add one secret and two variables. The local pipeline is proven; the CI run and the real SignPath path wait
for a push and your SignPath account.**

## Performance

| Metric | Value |
|--------|-------|
| Duration | ~1 session |
| Started | 2026-12-14 |
| Completed | 2026-12-15 |
| Tasks | 3 auto completed; 1 human-action checkpoint answered "later" |
| Files modified | 11 (2 created) |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: Two-round signing, test certificate | Pass (local) | Verified in APPLY on a dummy SDK; re-checked 2026-12-15 on an NSIS-built PE: sign → verify exit 0; a single modified byte → verify exit 1; non-PE input refused before touching it |
| AC-2: CI uses SignPath when configured, else the test signer | Implemented; CI run pending | ci.yml parses; every SignPath step is guarded by the secret, test steps by its absence; policy release-signing on `refs/tags/v*`, else test-signing. Never run on GitHub (branch not pushed) |
| AC-3: The install test proves the signatures | Implemented; CI run pending | `-ExpectSigner` + `signatures` check (setup, installed bin\cstar.exe, zip's bin\cstar.exe); Valid required for a real certificate; SKIP without the flag (CI=true → FAIL) |
| AC-4: The code-signing policy | Pass | README "Code signing policy" + code-signing.md: the SignPath sentence, signed/unsigned files, roles, CI-only builds, privacy statement, your step-by-step setup |
| AC-5: Gates green; SignPath pending your account | Pass (local half) | 2026-12-15: make 0 warnings; make test 403/403; smoke 1419/1419; check_docs 347 links 0 broken, 55 samples passed |

## Accomplishments

- A signing order where the hashes always match what is shipped: SHA256SUMS and the winget hash are made after round 2 (`make sums`, then `make winget`)
- One pipeline for both certificates: the test signer proves the mechanics on every push; SignPath takes over when its secret exists
- The policy text SignPath Foundation requires before it accepts a project is now published in the repo

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Task 1: sign-test.sh, make sums | `ebb05d5` | feat | Test CA + osslsigncode sign/verify; `sums` target; release-order comment |
| Task 2: CI two rounds; signatures check | `26de366` | feat | dist job split into rounds; SignPath/test paths; `signer` job output; `-ExpectSigner` |
| Task 3: Policy, your steps, docs | `d7d5d5b` | docs | README policy, code-signing.md, build guide, Installing guide, CHANGELOG, CLAUDE.md |

Plan: `5424d2d`; apply state: `fcb0556`.

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `tools/dist/windows/sign-test.sh` | Created | Throwaway CA + code-signing cert; sign (mtime kept), verify; PE check |
| `Makefile` | Modified | `sums` target (called by `dist`), the documented release order |
| `.github/workflows/ci.yml` | Modified | Two signing rounds via SignPath or the test signer; notice; `signer` output to windows-install |
| `tests/dist/test_windows_setup.ps1` | Modified | `-ExpectSigner`, `signatures` check |
| `docs/development/code-signing.md` | Created | How it works, what stays unsigned and why, your SignPath steps |
| `README.md`, `docs/README.md` | Modified | Code signing policy section; index link |
| `docs/development/building-and-testing.md` | Modified | Release order, sign-test.sh, the signatures check, osslsigncode |
| `Installing guide.md` | Modified | SmartScreen: v0.4.0 releases signed; previews/CI builds may say "unknown publisher" |
| `CHANGELOG.md`, `CLAUDE.md` | Modified | Unreleased/Added; dist and windows-install lines |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| No unsigned fallback when SignPath is configured | A silent unsigned release would defeat the point | A SignPath outage blocks the release job |
| `dist-old/` stays unsigned | It is only an upgrade source in tests | Upgrade checks unaffected |
| uninstall.exe left unsigned | NSIS writes it at install time; signing needs `!uninstfinalize` and a third round | Listed in the policy; deferred |

## Deviations from Plan

None in the delivered work. Re-verification on 2026-12-15 used an NSIS-built PE as the stub (this machine has no
lld, so the clang `--target=x86_64-w64-windows-gnu` stub could not link); the plan names that as the fallback.

### Deferred Items

- SignPath Foundation account, project, artifact configurations (`exes`, `setup`), policies, and the GitHub secret
  `SIGNPATH_API_TOKEN` + variables `SIGNPATH_ORGANIZATION_ID`, `SIGNPATH_PROJECT_SLUG`: checkpoint answered "later"
- The first CI run of the signing rounds and the `signatures` check: needs the branch pushed
- Signing uninstall.exe (`!uninstfinalize`)

## Issues Encountered

None.

## Next Phase Readiness

**Ready:**
- 10-05 (release pipeline + v0.4.0) can tag `v0.4.0`; the tag selects the release-signing policy automatically

**Concerns:**
- Until SignPath accepts the project (days to weeks), a v0.4.0 setup would be signed only with the test certificate,
  which Windows doesn't trust (SmartScreen still warns). 10-05 must decide: wait for SignPath, or ship v0.4.0 unsigned
  and sign later
- CI for 10-01 to 10-04 has never run: needs GitHub credentials on this machine

**Blockers:**
- None for planning 10-05

---
*Phase: 10-installers-release, Plan: 04*
*Completed: 2026-12-15*
