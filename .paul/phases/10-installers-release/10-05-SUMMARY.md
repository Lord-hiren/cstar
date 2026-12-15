---
phase: 10-installers-release
plan: 05
subsystem: release
tags: [release, v0.4.0, github-actions, gh-release, changelog, install-guide]

requires:
  - phase: 10-installers-release
    provides: 10-03 packages/winget manifests, 10-04 signing modes and the signer output
provides:
  - a `release` CI job that publishes a v* tag's tested packages to a GitHub Release
  - an unsigned mode for tags without SignPath (and `-ExpectSigner unsigned`)
  - tools/release/release-notes.py (CHANGELOG section → release notes)
  - INSTALL.md (replaces "Installing guide.md")
  - the cstar 0.4.0 release commit 2c5a001 and the annotated tag v0.4.0 (local)
affects: [Phase 10 transition, v0.4 milestone completion, every later release]

key-files:
  created: [tools/release/release-notes.py, INSTALL.md (renamed)]
  modified: [.github/workflows/ci.yml, Makefile, tests/dist/test_windows_setup.ps1, CHANGELOG.md, README.md, SPEC.md, CLAUDE.md, src/main.cpp, editors/vscode/package.json, docs/development/building-and-testing.md, docs/development/code-signing.md, tools/dist/windows/cstar.nsi, tools/dist/linux/make-packages.sh, tools/dist/linux/README.txt, tools/sdk/README.txt]

key-decisions:
  - "Tags without SIGNPATH_API_TOKEN are published unsigned (your answer); branches stay test-signed"
  - "Release version 0.4.0, published only by CI after all five test jobs pass on the tag"
  - "The CHANGELOG [0.4.0] section summarises everything since 0.3.0, because 0.4.0-preview.1 was never published"
  - "Publish checkpoint answered \"later\" (\"next\"): nothing pushed"

patterns-established:
  - "Release = bump kVersion + editor version, CHANGELOG [X] section, gates here and in a fresh clone, annotated tag; CI publishes on the tag push"
  - "`make print-version` is the single source CI checks a tag against"

duration: one session
completed: 2026-12-15
description: "cstar 0.4.0 is committed and tagged locally, and pushing the tag makes CI rebuild, test and publish the GitHub Release itself (unsigned until SignPath); INSTALL.md replaces the old guide"
type: Summary
about: "cstar"
---

# Phase 10 Plan 05: Release pipeline and cstar 0.4.0 Summary

**cstar 0.4.0 is ready to publish. The release commit `2c5a001` and the annotated tag `v0.4.0` exist locally, and
one `git push origin v0.4.0` makes CI rebuild and test the packages and then create the GitHub Release from those
same files. Nothing is on GitHub yet: the publish checkpoint was answered "later".**

## Performance

| Metric | Value |
|--------|-------|
| Duration | one session (2026-12-15) |
| Tasks | 3 auto completed; 1 human-action checkpoint answered "later" |
| Files modified | ~25 (1 created, 1 renamed) |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: A tag publishes only what CI tested | Implemented; CI run pending | The tag-vs-version check was tested as a snippet (a matching tag passes, `v9.9.9` fails). The release job needs all 5 jobs and alone has `contents: write` (checked by parsing the YAML). actionlint: no new findings (the same 8 info/style shellcheck notes as before) |
| AC-2: Unsigned on a tag until SignPath | Implemented; CI run pending | Signer mode `unsigned` skips both rounds; `-ExpectSigner unsigned` requires NotSigned. The .ps1 parses in pwsh (0 errors) |
| AC-3: Release notes from the CHANGELOG | Pass | `0.4.0`/`0.3.0` give their sections with absolute links (bare anchors → CHANGELOG.md#…); a missing or empty section exits 1 |
| AC-4: INSTALL.md | Pass | winget, setup, zip, .deb, .tar.gz, SHA256SUMS on both OSes, upgrade/uninstall, VS Code; asset names = `make -n dist VERSION=0.4.0`; no live "Installing guide.md" link; check_docs green |
| AC-5: The 0.4.0 release commit | Pass | `cstar 0.4.0`; gates here and in a fresh clone (make 0 warnings, 403/403, smoke 1419/1419, docs 356 links + 55 samples); `make windows sdk dist` + `make winget` warning-free, the 4 packages verify against SHA256SUMS; tag v0.4.0 → 2c5a001 |
| AC-6: Published | Not done (deferred) | The checkpoint was answered "later". `git ls-remote` shows GitHub main still at 755837f, with no branch and no tag |

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Task 1: CI release pipeline | `cdfde78` | feat | Tag trigger, `print-version` check, unsigned mode, release job, release-notes.py, docs |
| Task 2: INSTALL.md | `46e3ec0` | docs | Renamed and rewritten; links updated |
| Task 3: Release commit | `2c5a001` | release | Version sweep, CHANGELOG [0.4.0], package texts; tag v0.4.0 |

Plan `e2282a3`; apply state `f2f628d`.

## Version-mention classification (04-01 rule)

- **Changed (current-version statements):**
  - `kVersion`, the editor `package.json` (0.3.0 → 0.4.0);
  - SPEC title, intro, `--version`, §10 "since", §12 heading;
  - README, docs/README, known-issues, language-tour, quick-reference, cli, getting-started;
  - CLAUDE.md.
- **Kept (history):**
  - the CHANGELOG `[0.4.0-preview.1]` section;
  - the Makefile comment on `~preview`;
  - INSTALL.md's two notes about what preview.1 did with a BOM;
  - building-and-testing "How the packages were tested (0.4.0-preview.1)";
  - every "since 0.3.0" feature tag.

## Deviations from Plan

| Type | Count | Impact |
|------|-------|--------|
| Boundary touched (display text only) | 1 | `cstar.nsi`'s welcome text and header comments said "a preview"; they now say "cstar ${VERSION} for Windows". No install behaviour changed. The same wording fix went into make-packages.sh's .deb description and the SDK and Linux READMEs |
| Scope additions | 2 | `make print-version` (the single version source for the CI check); release-notes.py also rewrites bare `#anchors` to CHANGELOG.md at the tag |
| Environment | 1 | llvm-mingw 20261104 (the CI version) downloaded into `~/toolchains` so `make windows sdk dist` could run here |

The local `.deb` depends on glibc 2.38 because this machine runs Ubuntu 24.04. CI builds the published driver in
ubuntu:22.04 (2.34) and checks that.

### Deferred Items

- **Publish:**
  1. Push `phase-9-windows-ci` and `phase-10-v04-release`, then `main`, fast-forwarded.
  2. Wait for CI to pass. This is the first CI run of 10-01 to 10-05.
  3. `git push origin v0.4.0`.
  4. Check the release assets against SHA256SUMS through the API.
- winget-pkgs submission, after the release exists.
- If CI on main fails before the tag is pushed: fix it, then move the tag (`git tag -fa v0.4.0`), which is safe only while the tag is unpushed.

## Next Phase Readiness

**Ready:** all five Phase 10 plans are done locally. The transition can mark Phase 10 complete. The v0.4 milestone
is code-complete, and its last "done when" item (an installer downloadable from GitHub Releases) waits only on your
push.

**Concerns:**
- None of the CI changes in 10-01 to 10-05 has run on GitHub.
- 0.4.0's Windows files are unsigned, so SmartScreen warns.

**Blockers:** none for the transition; publishing needs GitHub credentials.

---
*Phase: 10-installers-release, Plan: 05*
*Completed: 2026-12-15*
