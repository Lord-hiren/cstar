---
phase: 07-bundled-compiler
plan: 02
subsystem: packaging
tags: [windows-port, installer, nsis, deb, tarball, debootstrap, glibc, path, preview-release]

# Dependency graph
requires:
  - phase: 07-bundled-compiler
    provides: "07-01: build-win/sdk/ (cstar.exe + trimmed llvm-mingw) that runs with nothing on PATH"
provides:
  - "make dist: dist/ with the Windows setup .exe and zip, the Linux .deb and .tar.gz, and SHA256SUMS, all named 0.4.0-preview.1"
  - "A per-user Windows installer that adds cstar to PATH without disturbing it and uninstalls cleanly"
  - "Linux packages that run on glibc 2.34+ (Ubuntu 22.04+, Debian 12+), via a driver built on Ubuntu 22.04"
  - "cstar --version = cstar 0.4.0-preview.1; the CHANGELOG's first 0.4 preview section"
affects: [Phase 9 CI (build the packages, the portable Linux driver), Phase 10 release (signing, winget, MSI, publishing), the editor (Run in PowerShell), the lexer (BOM / UTF-16 sources)]

# Tech tracking
tech-stack:
  added: ["NSIS 3.09 (makensis, in WSL)", "dpkg-deb", "debootstrap (Ubuntu 22.04 build and test chroots)", "p7zip (setup listing)"]
  patterns:
    - "Build release binaries on the oldest supported base (an Ubuntu 22.04 chroot) and read the glibc they need from the binary into the package metadata"
    - "Test an installer by snapshotting the state it touches (PATH value and type) and comparing byte for byte after uninstall"
    - "A helper that edits user state refuses malformed input before opening anything"

key-files:
  created:
    - tools/dist/windows/cstar.nsi
    - tools/dist/windows/pathedit.c
    - tools/dist/linux/make-packages.sh
    - tools/dist/linux/install.sh
    - tools/dist/linux/README.txt
    - tools/dist/linux/build-portable.sh
  modified:
    - src/main.cpp
    - src/cpu_fingerprint.cpp
    - Makefile
    - .gitignore
    - Installing guide.md
    - CHANGELOG.md

key-decisions:
  - "Version name 0.4.0-preview.1 (Debian 0.4.0~preview.1, Windows file version 0.4.0.0); kVersion stays the single source"
  - "NSIS per-user setup with a C PATH helper (NSIS strings stop at 1024 characters; PowerShell rewrites REG_EXPAND_SZ as REG_SZ)"
  - "Package the Linux driver built on Ubuntu 22.04 (glibc 2.34), not the Ubuntu 24.04 one (glibc 2.38)"
  - "Install-test the setup on this PC (checkpoint, your choice)"

patterns-established:
  - "Package metadata is measured, not written by hand (glibc from objdump; file lists compared with 7z/zipfile)"

# Metrics
duration: ~5 h of work over three sessions (plan 2026-11-26 08:53Z → last commit 2026-12-07 17:23Z; most of the elapsed time was a stalled mirror and a session break)
started: 2026-11-26T08:53:02Z
completed: 2026-12-07T17:29:50Z
description: "Shareable cstar 0.4.0-preview.1 packages: a per-user Windows setup (46 MB) and zip, a Linux .deb and .tar.gz for glibc 2.34+, each tested by installing, running and uninstalling; Phase 7 complete"
type: Summary
about: "cstar"
---

# Phase 7 Plan 02: Preview installers for Windows and Linux — Summary

**cstar now comes as files you can share.** `make dist` writes a Windows setup program and zip, a Linux `.deb`
and `.tar.gz`, and `SHA256SUMS`, all named `0.4.0-preview.1`. Each was tested by installing it, running
programs and uninstalling it:
- the Windows setup on this PC (twice; the second run on the final build);
- the `.deb` on a clean Ubuntu 22.04;
- the `.tar.gz` into a prefix.

| File | Size | Tested |
|---|---:|---|
| `cstar-0.4.0-preview.1-windows-x64-setup.exe` | 48.3 MB | silent install into `…\cstar test é`; Apps entry; PATH; a new terminal runs `cstar --version`, `run` (first program 1.6 s, cached 0.05 s), `build` and the `.exe`; reinstall (no second PATH entry); uninstall → PATH byte-identical, keys and cache gone |
| `cstar-0.4.0-preview.1-windows-x64.zip` | 76.2 MB | exactly the SDK's 3358 files under one top folder (the SDK itself passes `make test-windows`) |
| `cstar_0.4.0~preview.1_amd64.deb` | 0.76 MB | clean Ubuntu 22.04 (glibc 2.35): `apt install ./…deb` pulls clang 14 and `libcurl4-openssl-dev` (122 packages); 369/369 cases; `apt purge` leaves nothing |
| `cstar-0.4.0-preview.1-linux-x86_64.tar.gz` | 1.0 MB | `install.sh --prefix`, `run`, `build`, `--uninstall` → no file left |
| `SHA256SUMS` | — | `sha256sum -c` ok |

| Gate | Result |
|---|---|
| Linux | make warning-free; make test **384/0**; A/B **368/368** identical vs `869de6e` |
| The packaged (Ubuntu 22.04-built) driver on Ubuntu 24.04 | **369/369** cases |
| Windows | make test-windows **369/369** + **7/7** end-to-end |
| `pathedit.exe` against a throwaway key | **32/32**, the real PATH untouched |
| Editor / docs | smoke **1363/0**; check_docs **336** links / 0 broken + 53 samples |
| Fresh clone of `98302e4` | make, make test 384/0, make sdk, make dist, check_docs, smoke 1363/0, clean `git status` |

## Acceptance Criteria Results

| Criterion | Status | Notes |
|-----------|--------|-------|
| AC-1: The preview version | ✅ Pass | `cstar 0.4.0-preview.1` from `build/cstar` and `cstar.exe`. `VERSION`, `DEB_VERSION` and `VI_VERSION` are derived from `kVersion`. CHANGELOG has `[0.4.0-preview.1] — 2026-11-26`. 13 docs' current-version statements updated; "since 0.3.0" tags kept |
| AC-2: A Windows setup program and a portable zip | ✅ Pass | Built by `makensis -WX` with no warnings. The 7z listing equals the SDK plus `uninstall.exe`. Manifest: `asInvoker`. The install test (checkpoint: "install here") passed in full, twice. The user PATH stayed byte-identical (`REG_EXPAND_SZ`, 432 characters) after uninstall |
| AC-3: Linux .deb and .tar.gz | ✅ Pass | The packaged driver needs only libc/libm, glibc 2.34, and no GLIBCXX. Clean Ubuntu 22.04: install, 369/369, purge leaves nothing. `install.sh` installs and uninstalls cleanly. `SHA256SUMS` lists all four files. (Planned for glibc 2.34; reaching it took the Ubuntu 22.04 build, see Deviations) |
| AC-4: Documented, and nothing else broke | ✅ Pass | Installing guide, building-and-testing, CHANGELOG, README, CLAUDE.md. All gates are green, including the fresh clone. A real VS Code on Windows shows a diagnostic for a broken file. Run works with Command Prompt but not with PowerShell, the default; the guide gives the workaround and it is deferred (the plan's stated fallback) |

## Accomplishments

- **Someone with a Windows PC and nothing else can install cstar and run a program.** The setup asks for no
  administrator rights, puts `cstar` on PATH, and uninstalls without a trace.
- **The installer protects what it touches.** PATH is edited by a C helper that keeps its type and every other
  byte. The setup refuses a folder that already holds other files, and the uninstaller deletes only what was
  installed.
- **Linux packages reach Ubuntu 22.04 and Debian 12.** The packaged driver is built in an Ubuntu 22.04 chroot,
  and the `.deb` states the glibc it measured. This was also the first real test of the documented minimum,
  clang 14: every case passed with it.

## Task Commits

| Task | Commit | Type | Description |
|------|--------|------|-------------|
| Plan | `75ab122` | docs | Plan 07-02 |
| Task 1: version + Windows setup and zip | `58121a9` | feat | `kVersion` 0.4.0-preview.1; `cstar.nsi`, `pathedit.c`, `make dist-windows`; `/dist/` ignored |
| Task 2: Linux packages | `4674535` | feat | `make-packages.sh`, `install.sh`, `build-portable.sh`; the static-libstdc++ driver without `-lcurl`; `make dist`; a clang ≤15 sign-compare fix |
| Checkpoint | — | decision | Install the setup on this PC to test it |
| Fix (found in Task 3) | `a20dad1` | fix | `pathedit` refuses anything but an absolute folder path |
| Task 3: docs | `98302e4` | docs | Installing guide, building the packages, CHANGELOG section, version sweep |

Plan metadata: committed with this SUMMARY (the Phase 7 transition commit).

## Files Created/Modified

| File | Change | Purpose |
|------|--------|---------|
| `tools/dist/windows/cstar.nsi` | Created | The setup: per user, PATH option, Apps entry, folder checks, upgrade in place, exact uninstall |
| `tools/dist/windows/pathedit.c` | Created | Adds/removes one folder in `HKCU\Environment\Path`; keeps the value type and bytes; refuses malformed folders |
| `tools/dist/linux/make-packages.sh` | Created | The `.deb` (`dpkg-deb --root-owner-group`, measured `libc6` dependency) and the `.tar.gz` |
| `tools/dist/linux/install.sh`, `README.txt` | Created | The `.tar.gz` installer and its README (with the measured glibc) |
| `tools/dist/linux/build-portable.sh` | Created | Builds the packaged driver in an Ubuntu 22.04 `debootstrap` chroot |
| `src/main.cpp` | Modified | `kVersion` = `0.4.0-preview.1` |
| `src/cpu_fingerprint.cpp` | Modified | A cast for clang ≤15's `int __get_cpuid_max` (no warning with clang 14) |
| `Makefile` | Modified | `VERSION` from `kVersion`; driver link `-static-libstdc++ -static-libgcc`, no `-lcurl`; `dist`, `dist-windows`, `dist-linux`, `LINUX_CSTAR`; `clean` removes `dist/` |
| `.gitignore` | Modified | `/dist/` (anchored: `tools/dist/` is source) |
| `Installing guide.md` | Rewritten | Each download, its requirements, SmartScreen, checksums, uninstalling, build from source, VS Code on Windows, troubleshooting |
| `docs/development/building-and-testing.md` | Modified | "Building the packages"; the driver link |
| `CHANGELOG.md` | Modified | `[0.4.0-preview.1]` section |
| `README.md`, `SPEC.md`, `CLAUDE.md`, `docs/README.md`, `docs/guide/{cli,getting-started,quick-reference,language-tour}.md`, `docs/reference/known-issues.md`, `docs/internals/architecture.md` | Modified | Current version, Windows as a supported platform (SPEC §10/§12), `make dist`, `tools/dist/` |

## Decisions Made

| Decision | Rationale | Impact |
|----------|-----------|--------|
| NSIS for the preview setup | It builds in WSL (`apt install nsis`), installs per user, and winget accepts NSIS installers | An MSI (WiX/wixl) remains an option for Phase 10 |
| A C helper for PATH, not NSIS or PowerShell | Your PATH is `REG_EXPAND_SZ`. NSIS strings stop at 1024 characters, and PowerShell writes `REG_SZ` | Remove undoes add exactly, which the tests proved byte for byte |
| Package the Ubuntu 22.04-built Linux driver | Built on 24.04, even a static libstdc++ needs glibc 2.38 | The packages cover Ubuntu 22.04+, Debian 12+ and Fedora 35+. Release builds need root and `debootstrap` (`build-portable.sh`) |
| Install-test on this PC (checkpoint) | Windows Sandbox is not enabled | Real evidence. Your PC is unchanged afterwards: PATH identical, keys gone, `%LOCALAPPDATA%\cstar` recreated empty as it was |
| No personal e-mail in packages | Privacy | Maintainer/Publisher is "cstar project" with the repository URL; lintian flags `malformed-contact` (advisory) |

## Deviations from Plan

### Summary

| Type | Count | Impact |
|------|-------|--------|
| Spec fix during apply | 1 | The portable Linux driver build (glibc) |
| Auto-fixed | 4 | `pathedit` hardening; the Makefile `dist` clash; `.gitignore` matching `tools/dist`; a clang 14 warning |
| Scope additions | 2 | The folder guard and earlier-install handling in the setup; the measured glibc in the package metadata |
| Deferred | 3 | VS Code Run in PowerShell; BOM/UTF-16 sources; lintian advice |

**Total impact:** every acceptance criterion is met. One test incident touched your PATH; it was restored
immediately, and the code that allowed it was fixed and is covered by a test.

### Spec fix during apply

**Static libstdc++ was not enough for glibc 2.34.**
- **Found during:** Task 2. With `-static-libstdc++ -static-libgcc` the driver needed **GLIBC_2.38**:
  `_dl_find_object` (2.35), `arc4random` (2.36) and `__isoc23_strtoul` (2.38), all from Ubuntu 24.04's static
  libstdc++/libgcc.
- **Fix:**
  - `tools/dist/linux/build-portable.sh` builds the same sources in an Ubuntu 22.04 `debootstrap` chroot (clang
    14), giving glibc 2.34;
  - `make dist LINUX_CSTAR=build/jammy/cstar` packages that driver;
  - `make-packages.sh` reads the glibc from the binary, so a package built from `build/cstar` honestly says
    2.38.
- **Commit:** `4674535`.

### Auto-fixed Issues

**1. [Safety] `pathedit` modified the real user PATH during a test**
- **Found during:** Task 3, the helper's tests. A test passed `"C:\…\BIN\"` from Windows PowerShell 5.1. The C
  runtime read `\"` as a literal quote, so the folder argument swallowed `--key <test key>`. `pathedit` then saw
  no test key and appended the text to `HKCU\Environment\Path`.
- **Restored:** at once, from the value-and-type snapshot taken before the tests, and compared identical.
- **Fix:** only an absolute folder (`X:\…` or `\\server\…`) is accepted. It may not contain `"`, `<`, `>`, `|`,
  `?`, `*`, `;`, a control character, or a `:` after the drive. Anything else exits with code 2 before any key
  is opened. The test script now passes arguments with explicit quoting.
- **Verification:** 32/32, including that exact command line (refused), and "the real user PATH is untouched".
- **Commit:** `a20dad1`.

**2. [Build] `dist` was both the phony target and the directory rule.** `$(DIST):` overrode the `dist` recipe
(make warned) and made `| $(DIST)` order-only prerequisites recursive. Now each recipe runs `mkdir -p`. Commit
`4674535`.

**3. [Repo] `.gitignore`'s `dist/` also hid `tools/dist/`.** Anchored to `/dist/`. Commit `58121a9`.

**4. [Build] clang 14 warned on `src/cpu_fingerprint.cpp:54`** (`-Wsign-compare`: clang ≤15 declares
`__get_cpuid_max` as returning `int`). Fixed with a cast; clang 14 and 18 are both warning-free now. Commit
`4674535`.

### Scope Additions

- **The setup guards its folder:**
  - it refuses a folder that already holds other files (so removing `bin\` and `toolchain\` can never touch
    someone else's files) or that is longer than 150 characters;
  - it uninstalls an earlier install in another folder first, so an old `cstar` can never come first on PATH.
- **The glibc requirement is measured,** in `make-packages.sh`'s `Depends` and README.

### Deferred Items

- **VS Code Run button on Windows with PowerShell** (the default terminal): the extension sends
  `"cstar" run "…"` (`extension.js:718`), and PowerShell needs `& "cstar" …`. It works with Command Prompt,
  and the guide says so. Diagnostics work. → Phase 10 (the editor finds the SDK).
- **Sources saved by Windows PowerShell 5.1 are refused:**
  - `>` / `Out-File` write UTF-16, and `-Encoding utf8` adds a BOM;
  - the lexer stops with `unexpected character` at 1:1, a confusing message;
  - the fix is to accept a UTF-8 BOM and give a clear UTF-16 message, SPEC first;
  - the guide documents the safe ways to create a file. → the next small plan (recommended).
- **lintian advice on the `.deb`:** `malformed-contact` (no e-mail by choice), `no-changelog`,
  `no-manual-page`. → Phase 10.

## Issues Encountered

| Issue | Resolution |
|-------|------------|
| `archive.ubuntu.com` reached about 30 KB/s, and single connections to any mirror stalled for minutes | `in.archive.ubuntu.com`; wget and apt timeouts of 15–20 s with retries; apt's packages fetched in parallel with curl into its cache (apt still resolves them). The base system downloaded once (128 MB tar) and was reused for both chroots |
| Stopping a background task from Windows does not stop its processes in WSL | The follow-up script stopped the earlier run's processes itself |
| The session ended mid-run; the scratchpad and the task output were cleared | Results were rebuilt from the logs in WSL. Everything was then rebuilt from the final source and every check rerun, the Windows install test included |
| This shell's PATH lacks `System32` (`powershell.exe`, `reg.exe`, `cmd.exe` by name) | Full paths in the test scripts |
| `%LOCALAPPDATA%\cstar` already existed (empty) before the test | Recreated empty after each uninstall, so the PC ends as it began |

## Next Phase Readiness

**Ready:**
- **Phase 7 is complete:** a bundled compiler, plus installable packages for Windows and Linux.
- **Phase 8 (program arguments and environment)** is a language feature with no dependency on packaging. The
  packages need only a rebuild for new versions.

**Concerns:**
- **Two Windows first-run traps:** Run in a PowerShell terminal, and UTF-16/BOM files. Both are documented with
  workarounds, and both should be fixed before the preview reaches many people.
- **Linux release builds need root, `debootstrap` and the network,** and the Windows ones need the 191 MB
  llvm-mingw. Phase 9 CI should cache both, or build in an `ubuntu:22.04` container.
- **The files are unsigned,** so SmartScreen warns (Phase 10).

**Blockers:**
- None. Publishing the preview (tag `v0.4.0-preview.1`, a GitHub pre-release with the `dist/` files) is your
  decision.

---
*Built with PAUL Framework v1.4 · https://chrisai.cv/skool · https://youtube.com/@chris-ai-systems*
*Phase: 07-bundled-compiler, Plan: 02*
*Completed: 2026-12-07*
