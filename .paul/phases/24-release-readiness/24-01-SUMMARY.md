---
phase: 24-release-readiness
plan: 01
subsystem: release
tags: [release, version, changelog, docs, packages, 0.7.0]

requires:
  - phase: 10-installers-release
    provides: "the release pipeline: kVersion → package names, release-notes.py, make dist / make sums"
provides:
  - "cstar 0.7.0 in the tree: kVersion, the editor's version, CHANGELOG [0.7.0] with highlights since 0.3.0"
  - "reader-facing docs, SPEC and editor hovers label never-published versions' features as 0.7.0, with status notes made true"
  - "every local gate green on 0.7.0, and the four cstar-0.7.0 packages with SHA256SUMS"
affects: [24-02 records and CI on the candidate, 25 publish 0.7.0]

key-files:
  created: []
  modified: [src/main.cpp, editors/vscode/package.json, CHANGELOG.md, CLAUDE.md, SPEC.md, INSTALL.md, README.md, docs/README.md, docs/guide/*.md (builtins, cli, getting-started, gotchas, language-tour, quick-reference, native-interop, packages, publishing), docs/reference/known-issues.md, docs/reference/spec-map.md, docs/development/building-and-testing.md, docs/development/code-signing.md, docs/internals/runtime.md, docs/contracts/m1-semantics.md, docs/design/interop-notes.md, tests/spikes/interop/README.md, editors/vscode/src/extension.js, editors/vscode/README.md, install-vscode-extension.sh]

key-decisions:
  - "Your answer: features and notes that name a never-published version (0.4.0, 0.5, 0.6.0, v0.7) say 0.7.0, SPEC headings included (numbers unchanged, anchors relinked)"
  - "Contributor-facing milestone history stays (code comments, internals 'added in v0.4', the design record, smoke-test section titles)"

duration: ~20min
started: 2026-12-29T06:37:24Z
completed: 2026-12-29T06:54:05Z
description: "The tree is cstar 0.7.0: version, CHANGELOG section, a sweep that makes every reader-facing version label and status note true, and all local gates and packages green"
type: Summary
about: "cstar"
---

# Phase 24 Plan 01: cstar 0.7.0 — version, CHANGELOG, sweep, gates and packages Summary

**`cstar --version` prints `cstar 0.7.0`. CHANGELOG.md has its `[0.7.0]` section covering everything since 0.3.0.
SPEC, the guides, INSTALL.md, README and the editor's hovers name 0.7.0 wherever they named a version that was
never published. Every local gate passes, and `make dist` builds the four 0.7.0 packages with a matching
SHA256SUMS. Nothing was pushed.**

## Performance

| Metric | Value |
|--------|-------|
| Duration | ~20 min |
| Tasks | 3 of 3 completed (all qualified PASS) |
| Files modified | 28 (4 in Task 1, 24 in Task 2, none in Task 3) |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: the version is 0.7.0 | Pass | `build/cstar --version`, `build-win/cstar.exe --version` and `build-win/sdk/bin/cstar.exe --version`: `cstar 0.7.0`; `make -s print-version`: `0.7.0`; package.json `"version": "0.7.0"` |
| AC-2: the CHANGELOG describes 0.7.0 | Pass | `release-notes.py 0.7.0` prints the section (221 lines): first release since 0.3.0, 13 highlights over v0.4–v0.7, the former Unreleased Added/Changed/Fixed incl. the Windows git fix; 0 link targets that are not http(s); empty `[Unreleased]` above; `[0.4.0]` says tagged, never published, ships in 0.7.0 |
| AC-3: no reader-facing text names an unpublished version | Pass | Remaining-mentions listing: every line is on the stays list below; `check_docs.py --links` 455 checked, 0 broken (5 quick-reference links to changed builtins.md headings fixed) |
| AC-4: every gate passes and the 0.7.0 packages build | Pass | `make` 0 warnings; `CI=true make test` 587 passed, 0 failed, 0 skipped; smoke 1786/1786; `check_docs.py` 455 links / 72 samples / 36 commands, 0 failures; `make windows sdk` 0 warnings; `make dist` 0 warnings; `sha256sum -c SHA256SUMS` OK for all four |

## Accomplishments

- One version everywhere a reader looks: the driver, the editor, SPEC's title and status, README, INSTALL.md's
  file names and release link (`releases/tag/v0.7.0`), the docs index, the guides' `--version` lines, the
  known-issues title, the release procedure's tag example.
- The CHANGELOG's `[0.7.0]` opening is the GitHub release text: what 0.4 to 0.7 brought, in one list, with
  absolute links once release-notes.py has run.
- Status notes that had gone false are true again. For example:
  - "specified for 0.5; not implemented in 0.4.0";
  - "in development for 0.6";
  - "Packages are new in 0.7, which is still in development";
  - "The Windows version has been built but not yet run";
  - SPEC §1's "Linux x86_64 only", and §12's "No native interop yet";
  - README's "Next is v0.4".

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Task 1: version 0.7.0 and the [0.7.0] CHANGELOG section | `d8e59d1` | release | kVersion, package.json, CHANGELOG, CLAUDE.md |
| Task 2: version sweep | `6c40bd5` | docs | 24 files: version, labels, status notes, anchors |
| Task 3: every gate and the packages | — | — | no file changes; results recorded in STATE and here |

Plan: `d750224` (docs(plan)); the unify commit holds this summary and the state.

## Remaining version mentions (the stays list)

Each line that the listing grep still finds, and why it stays:

| Where | Mention | Why it stays |
|---|---|---|
| CHANGELOG.md below [0.7.0] | 0.4.0, 0.4.0-preview.1, … | historical record (only the false "first published 0.4 release" sentence changed) |
| INSTALL.md:95, :262 | `0.4.0-preview.1` | true troubleshooting for preview files that were shared |
| SPEC.md:4325, docs/guide/packages.md:96 | `cstar = "0.7"` | an example value of the manifest field |
| docs/performance/vs-node.md:14 | cstar 0.4.0 | the version measured (a record) |
| docs/development/building-and-testing.md:376 | (0.4.0-preview.1) | how those packages were tested (a record) |
| docs/development/building-and-testing.md:573, docs/internals/architecture.md:50–65, docs/internals/runtime.md:30, src/platform.h:7 | v0.4 / v0.6 / v0.7 | contributor-facing milestone history ("added in v0.4 for the Windows port") |
| docs/design/interop-notes.md | (v0.5), "in 0.5" | the design record of the v0.5 milestone (only its SPEC anchor changed) |
| docs/README.md:80 | v0.5 milestone | names the milestone the design was made for, and says it shipped in 0.7.0 |
| src/main.cpp:357, src/modules.cpp:553/617, src/codegen.cpp:1676, src/builtins.h:115–119, runtime/cstar_rt.h:97–563, editors/vscode/src/extension.js comments (86, 91–94, 182, 700–740, 1425, 1833), editors/vscode/test/smoke.js comments and section titles | 0.4.0 / 0.5 / 0.6 | code comments and test labels: development history |
| editors/vscode/test/smoke.js:2423/2427, tests/pkg/git_checks.sh:78 | `"Version"="0.4.0"`, `scan 0.4.0` | test data |
| editors/vscode/test/smoke.js:2513–2606 | `Coming in 0\.5` | negative checks (the text must stay absent) |
| tests/run_tests.sh:1232 | v0.4.0 tag's CI build | history of a check |
| Makefile:131, tools/dist/linux/make-packages.sh:13, tools/dist/windows/cstar.nsi:4–5 | 0.4.0~preview.1, e.g. 0.4.0 | comments that explain version formats by example |
| docs/guide/*, tests/*, bench/*, tools/hpcbench/* | 0.5 (and 0.6, 0.7 in data) | numbers, not versions (`2 ** 0.5`, `format(0.5, ".1%")`, bench data) |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed (false statements found while sweeping) | 6 | Docs and one message now true; no behaviour change |
| Files outside the plan's list | 1 | install-vscode-extension.sh |
| Deferred | 0 | — |

**Total impact:** corrections in sentences the sweep already touched, no scope creep into the README/INSTALL rewrite.

### Auto-fixed Issues

1. **SPEC §5.11.1 counted "eighty-seven" builtins.** Its own list sums to 92 (the number every other doc and
   §3.5 give; 78 reserved + 14 shadowable). Now ninety-two. (`6c40bd5`)
2. **builtins.md rule 5 and gotchas.md said only `args`/`env` (and `buffer`/`buffer_from`) are shadowable.**
   SPEC §3.5/§5.11.1 list fourteen. Both now say fourteen and name them (builtins.md) or give examples
   (gotchas.md). (`6c40bd5`)
3. **README:** "networking is limited to the HTTP client builtins" removed (TCP and the server exist), the
   "In development for 0.6" status sentence folded into the complete core, and "Next is v0.4" replaced by what
   0.7.0 brought and what follows (v0.8–v0.10). (`6c40bd5`)
4. **SPEC §1 and §12:** §1 said programs compile to Linux x86_64 only and did not list native interop,
   background programs or packages; §12 said "network I/O is limited to the HTTP client builtins". Both now
   describe 0.7.0, and the stale §13 interop bullet points at §15.9. (`6c40bd5`)
5. **CHANGELOG:** the background-programs entry said "The Windows version has been built but not yet run";
   the process manager is green on Windows (CI run 52063039468). The clause now says "on Linux and Windows".
   (`d8e59d1`)
6. **install-vscode-extension.sh told Windows users the CLI is "Linux-only until v0.4".** The message now says
   that diagnostics and Run need the cstar CLI (INSTALL.md) and VS Code warns until it is installed. The file
   was not in the plan's list. `bash -n` passes. (`6c40bd5`)

Also: SPEC §15/§16's double status notes ("specified for … not implemented in 0.4.0" plus "Implementation
status (… development)") were merged into one note each that says what 0.7.0 implements. The extension's
code comments with "0.5"/"0.6" were left alone, because they are history; only the hovers changed (17).

### Deferred Items

None.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| A hook refused a sed command with `§` and line continuations ("control characters") | The sed script went into a file (`sed -f`) |
| Git Bash rewrote `/mnt/c` script paths for wsl.exe | WSL scripts are started from PowerShell |
| Changing builtins.md headings broke 5 anchors in quick-reference.md | Found by `check_docs.py --links`, fixed; a repo-wide search found no other old anchors (editor included) |

## Next Phase Readiness

**Ready:**
- The release content for 0.7.0 is on `phase-24-release-readiness` (d750224 plan, d8e59d1, 6c40bd5).
- dist/ holds locally built 0.7.0 packages (git-ignored; CI builds the published ones from the tag).

**Concerns:**
- The packages here carry the local build driver. The portable Ubuntu 22.04 driver and the `.deb`'s glibc 2.34
  check run only in CI, so 24-02's CI run is the real check.
- The CHANGELOG date is 2026-12-29; Phase 25 changes it if the tag is pushed on another day.

**Blockers:**
- None. 24-02 needs your approval to push the branch.

---
*Phase: 24-release-readiness, Plan: 01*
*Completed: 2026-12-29*
