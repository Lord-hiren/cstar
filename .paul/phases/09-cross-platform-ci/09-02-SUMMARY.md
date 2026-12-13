---
phase: 09-cross-platform-ci
plan: 02
subsystem: testing / CI / packaging
tags: [ci, github-actions, make-dist, ubuntu-22.04, container, deb, tar-gz, nsis, install-tests, annotations]

# Dependency graph
requires:
  - phase: 09-01
    provides: "Windows CI (cached llvm-mingw downloads, the SDK artifact, windows-test, annotations)"
  - phase: 07-bundled-compiler
    provides: "make dist, build-portable.sh, the NSIS setup, make-packages.sh and install.sh"
provides:
  - "CI job dist: the Linux driver built with clang 14 in an ubuntu:22.04 container, then one `make windows sdk dist`; five files checked and uploaded"
  - "CI job linux-install: the .deb (whole suite through the installed driver) and the .tar.gz on ubuntu:22.04, debian:12, ubuntu:24.04"
  - "CI job windows-install: silent install, new terminal, reinstall, uninstall and PATH restore on Windows Server 2022 and 2025; the zip compared with the SDK"
  - ".github/ci-annotate.sh shared by every test job"
affects: [Phase 10 (the release pipeline attaches files CI already built and tested)]

# Tech tracking
tech-stack:
  added: ["ubuntu:22.04 / debian:12 / ubuntu:24.04 job containers", "windows-2025 runner", "actions at their Node 24 majors (checkout v7, cache v6, upload-artifact v7, download-artifact v8, setup-node v7, setup-python v7)"]
  patterns:
    - "Build once (dist), test the same bytes everywhere: the install jobs consume the dist artifacts"
    - "Install tests compare against what was tested (installed files byte-identical to the SDK windows-test used)"
    - "Scripts that change a system run only on throwaway systems (CI runners, containers, VMs)"

key-files:
  created:
    - .github/ci-annotate.sh
    - tests/dist/test_linux_packages.sh
    - tests/dist/test_windows_setup.ps1
    - .paul/phases/09-cross-platform-ci/09-02-SUMMARY.md
  modified:
    - .github/workflows/ci.yml
    - Makefile
    - docs/development/building-and-testing.md
    - CLAUDE.md

key-decisions:
  - "windows-build becomes dist; the container replays build-portable.sh's steps (checkout mounted read-only, copied in)"
  - "The actions moved to their Node 24 majors (the deferred 09-01 item), their breaking changes checked against this workflow"

patterns-established:
  - "Every push builds and install-tests the release packages; Phase 10 only attaches them"

# Metrics
duration: ~1 h of work (plan 2026-12-11 17:01Z; apply 2026-12-12 04:26Z → 04:43Z, three CI runs, one cancelled)
started: 2026-12-11T17:01:03Z
completed: 2026-12-13T08:52:07Z
description: "Every push now builds all five release packages with one make dist (Linux driver from an ubuntu:22.04 container, glibc 2.34) and install-tests them on clean systems: the .deb runs the whole suite 403/403 on Ubuntu 22.04, Debian 12 and Ubuntu 24.04, and the Windows setup passes 9/9 install checks on Server 2022 and 2025"
type: Summary
about: "cstar"
---

# Phase 9 Plan 02: The packages in CI — Summary

**Every push now builds the release packages the way a release would, then installs them on clean systems, uses
them, and uninstalls them.** One `make windows sdk dist` produces all five files. The Linux driver inside them is
built with clang 14 in an `ubuntu:22.04` container, so it needs only glibc 2.34. Three install jobs then test
those exact files on Ubuntu 22.04, Debian 12, Ubuntu 24.04 and Windows Server 2022 and 2025.

| CI run (`phase-9-windows-ci`) | Result |
|---|---|
| 48930741701 — `234c501` (Task 1: dist) | ✅ dist 248 s, linux 121 s, windows-test 102 s |
| 48931458295 — `e391b5b` (Task 2) | cancelled: the docs commit was pushed before it finished |
| 48931696352 — `1ddefc5` (the tip) | ✅ all 8 jobs |

## Performance

| Metric | Value |
|--------|-------|
| Apply | 2026-12-12 04:26Z → 04:43Z (on your PC); UNIFY 2026-12-13 on the Linux machine |
| Tasks | 3 of 3 completed |
| Files | 3 created, 4 modified |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: CI builds every package with one make dist | Pass | `dist` ✅ 235 s on the tip. Notice "Packages" lists the five files with SHA256SUMS; the check step verifies names from `cstar --version`, `sha256sum -c` and `libc6 (>= 2.34)`; both artifacts uploaded |
| AC-2: Linux packages install, work, uninstall | Pass | `linux-install` ✅ on all three: suite 403/0 through the installed `.deb` (clang 14.0.0, 14.0.6, 18.1.3), install checks 7/0 each (purge leaves nothing; `.tar.gz` install/run/build/uninstall) |
| AC-3: Windows setup installs, reinstalls, uninstalls cleanly | Pass | `windows-install` ✅ 9/0 on Server 2022 (10.0.20348) and 2025 (10.0.26100); first run 3.64 s / 2.38 s, cached 0.02–0.03 s |
| AC-4: readable failures, matching docs, nothing broke | Pass (one part by rehearsal) | Counts show as public notices in every test job; the docs commit `25b045a` matches the workflow. Local gates on 2026-12-13: `make` 0 warnings, `make test` 403/0, smoke 1384/0, `check_docs.py` 340 links + 55 samples. Failure annotations: `ci-annotate.sh` was compared on a FAIL/SKIP/error sample against the old inline awk (identical); no run failed during 09-02, so no live failure was shown. `make test-windows` was not run locally (this machine has no Windows); `windows-test` 387/0 + 8/0 in CI covers it |

## Accomplishments

- Release packages are built in CI from a clean checkout on every push. Before this plan they were built by hand
  on one machine (07-02).
- The `.deb` is proven on three distributions by running the whole suite through the installed driver, not just
  `--version`.
- The Windows setup is proven on two Windows Server versions, from silent install to PATH restored byte for byte.
- The deferred Node 20 warning (09-01) is gone: every action uses its Node 24 major.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Task 1: the dist job | `234c501` | ci | Linux driver in ubuntu:22.04, one `make dist`, check step, two artifacts, `ci-annotate.sh`, Node 24 actions, Makefile comment |
| Task 2: install tests | `e391b5b` | ci | `tests/dist/test_linux_packages.sh`, `tests/dist/test_windows_setup.ps1`, jobs `linux-install` and `windows-install` |
| Task 3: docs and CI | `25b045a` | docs | building-and-testing.md (CI, packages, install tests), CLAUDE.md CI section |

Plan metadata: `52af61c` (docs: plan). Also on the branch: `1ddefc5` (a project progress report, outside the plan).

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `.github/workflows/ci.yml` | Modified | jobs `dist` (replaces `windows-build`), `linux-install`, `windows-install`; Node 24 actions |
| `.github/ci-annotate.sh` | Created | turns `FAIL` blocks and counts into public annotations, shared by the test jobs |
| `tests/dist/test_linux_packages.sh` | Created | `.deb` + suite + purge, then `.tar.gz` install/use/uninstall |
| `tests/dist/test_windows_setup.ps1` | Created | setup install/use/reinstall/uninstall, PATH snapshot, zip check |
| `Makefile` | Modified | the `LINUX_CSTAR` comment names the CI container build |
| `docs/development/building-and-testing.md` | Modified | "Continuous integration", "Building the packages", new "Install tests for the packages" |
| `CLAUDE.md` | Modified | CI section lists the five jobs |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| The `ubuntu:22.04` container replays `build-portable.sh`'s steps instead of calling it | CI has no `debootstrap` chroot; same compiler and glibc | Local release builds keep `build-portable.sh`; CI and local produce the same glibc 2.34 dependency |
| Actions moved to their Node 24 majors | Deferred from 09-01; breaking changes checked (artifacts by name, no root package.json) | Deferred item closed |

## Deviations from Plan

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 0 | — |
| Scope additions | 0 | (`1ddefc5`, a progress report, sits on the branch but is not plan work) |
| Deferred | 0 | — |

**Total impact:** none. The plan was carried out as written. The UNIFY step ran a day later on another machine,
because STATE.md wasn't updated after APPLY on your PC.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| Run 48931458295 cancelled | A newer push superseded it; the tip's run covers the same commits and passed |
| STATE.md still said "awaiting approval" after APPLY | Reconciled here from the commits and the public CI API |

## Next Phase Readiness

**Ready:**
- Phase 10's release pipeline can attach the `cstar-<version>-packages` artifact that CI already built and
  install-tested.

**Concerns:**
- The packages remain unsigned (SmartScreen warns); upgrade-from-older-version tests aren't written yet (Phase 10).

**Blockers:** None

---
*Phase: 09-cross-platform-ci, Plan: 02*
*Completed: 2026-12-13*
