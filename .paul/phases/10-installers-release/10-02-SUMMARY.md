---
phase: 10-installers-release
plan: 02
subsystem: editor
tags: [vscode, windows, powershell, cmd, git-bash, cli-discovery, registry, cstar-path]

requires:
  - phase: 07-bundled-compiler
    provides: the setup program, its folder and the HKCU\Software\cstar InstallDir value the extension reads
provides:
  - a ▶ Run command quoted for the terminal's shell (PowerShell, cmd, POSIX)
  - CLI discovery in the Windows setup's folder, also with a stale PATH
  - CSTAR_PATH joined/split with the OS separator in the extension
  - real-Windows CI checks for both (written, not yet run)
affects: [10-03 installers (the registry value is now read by the editor), 10-05 release notes]

key-files:
  created: [editors/vscode/src/shell.js, editors/vscode/src/cli.js, editors/vscode/test/run_command.js, tests/editor/test_run_command_windows.ps1]
  modified: [editors/vscode/src/extension.js, editors/vscode/test/smoke.js, editors/vscode/package.json, tests/dist/test_windows_setup.ps1, .github/workflows/ci.yml, "Installing guide.md"]

key-decisions:
  - "The shell comes from vscode.env.shell (works with the ^1.75 engine); unknown → PowerShell on Windows, POSIX elsewhere"
  - "The registry and default-folder candidates apply only to the default name `cstar`"
  - "shell.js and cli.js have no vscode dependency, so Linux smoke and Windows CI call them directly"

completed: 2026-12-14
description: "The VS Code extension builds ▶ Run for PowerShell, cmd or bash, finds a setup-installed cstar with no settings, and uses ';' for CSTAR_PATH on Windows; the real-Windows proof is written for CI but not yet run"
type: Summary
about: "cstar"
---

# Phase 10 Plan 02: The editor on Windows Summary

**▶ Run now types a command the terminal's shell accepts (`& '…' run '…'` in PowerShell), the extension finds
cstar in the setup's folder, and `CSTAR_PATH` uses `;` on Windows. Logic proven on Linux; the real-Windows
checks wait for a push, and the VS Code click test for your Windows PC.**

## Performance

| Metric | Value |
|--------|-------|
| Completed | 2026-12-14 (one session) |
| Tasks | 2 of 2 auto tasks; the checkpoint answered "later" |
| Files changed | 15 outside `.paul/` (+549 / −55); 4 new |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: Run works in the terminal's shell | **Partial** | Smoke checks for every shell kind and quoting case; the Linux command is byte-identical; the bash/sh command really ran on a folder with `'`, `&`, `$`. PowerShell/cmd/Git Bash execution is in CI (`test_run_command_windows.ps1`), not yet run |
| AC-2: the CLI found on Windows by itself | **Partial** | Smoke checks with a faked win32 env and registry (default folder, custom InstallDir, registry failure, no LOCALAPPDATA, non-default name, duplicates); Linux list unchanged. The real check after a setup install (`extension_finds_cli`, custom folder with an e-acute) is in CI, not yet run |
| AC-3: CSTAR_PATH uses the OS separator | Pass | `path.delimiter` in `runCheck` and `resolveModule`; smoke asserts no `:` join/split is left |
| AC-4: proven on real Windows, documented | **Partial** | Docs (README, editor-extension.md, building-and-testing.md, Installing guide, CLAUDE.md) and CHANGELOG Fixed done; local gates green. CI half open (branch not pushed) |
| AC-5: real VS Code on Windows (checkpoint) | **Open** | You answered "next" at the checkpoint; recorded as "later" (Deferred Issues) |

## Verification Results

- `node editors/vscode/test/smoke.js` → 1419 passed, 0 failed (31 new checks; 30 failed on the previous extension)
- `make` → 0 warnings; `make test` → 403/0; `python3 tests/check_docs.py` → 339 links, 55 samples green
- `node test/run_command.js` printed the expected command for pwsh, cmd and bash; the bash command ran in bash and sh on `it's a test & co $x/hello.cst`
- `ci.yml` parses as YAML; the two PowerShell scripts were reviewed by reading only (no PowerShell on this machine)

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Plan | `ca8e85a` | docs | 10-02 plan |
| Task 1: Run per shell, CLI discovery, separator | `5beb4b4` | feat | shell.js, cli.js, extension wiring, smoke checks, run_command.js |
| Task 2: real-Windows checks, docs | `9744ad8` | test | test_run_command_windows.ps1, extension_finds_cli, CI step, docs, CHANGELOG |
| Task 3: checkpoint | — | — | answered "later" |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| Read the shell from `vscode.env.shell`, not `Terminal.state.shell` | The manifest allows VS Code ^1.75; `state.shell` needs 1.93 | A terminal whose profile differs from the default shell gets the default's quoting (rare; the cstar terminal is created with the default) |
| Run the shells in the Windows check through raw command lines (`-EncodedCommand`, `cmd /d /s /c "…"`, a script file for bash) | No PowerShell version re-parses the arguments, so the test sees what typing the line would | The check proves the shell's parsing, not VS Code's `sendText` |
| Registry/default-folder candidates only for the default name `cstar` | A custom name is the user's own command | Custom names are looked up on PATH only |

## Deviations from Plan

| Type | Count | Impact |
|------|-------|--------|
| Auto-fixed | 2 | Small |
| Scope additions | 1 | CLAUDE.md CI lines updated |
| Deferred | 2 | CI run; the VS Code checkpoint |

**Auto-fixed**
1. **An older smoke check would fail on Windows**: the default-candidates check compared basenames to `cstar`; on Windows they are `cstar.exe`. Now `cstar(.exe)`. Task 1.
2. **`Join-Path` on a missing `ProgramFiles(x86)`** would throw under `Stop` in the Run-command script; replaced by a guarded concatenation. Task 2.

**Planned verify that couldn't run here:** the .ps1 scripts (no PowerShell on this Linux machine) — reviewed by reading; CI runs them.

### Deferred Items
- CI for 10-01 and 10-02 (incl. the new Windows checks) — needs the branch pushed.
- 10-02 checkpoint: ▶ Run and squiggles in real VS Code on Windows — next session on the Windows PC.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| No Windows, PowerShell or GitHub credentials on this machine | Logic tested on Linux with injected platform/env/registry; real-Windows checks written for CI |

## Next Phase Readiness

**Ready:** 10-03 (release-grade installers) can rely on the editor reading `HKCU\Software\cstar` → `InstallDir`;
an upgrade must keep writing that value.

**Concerns:** Two plans' CI evidence and one manual check are outstanding; pushing (with your approval, once
credentials exist) would settle the CI part before 10-03 changes the installer.

**Blockers:** None for planning 10-03.

---
*Phase: 10-installers-release, Plan: 02*
*Completed: 2026-12-14*
