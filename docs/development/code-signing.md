# Code signing

cstar's Windows files are signed so that Windows can show who published them,
and SmartScreen doesn't warn "unknown publisher". Free code signing is
provided by [SignPath.io](https://about.signpath.io), with a certificate by the
[SignPath Foundation](https://signpath.org). This page explains:
- what is signed and how CI signs it;
- the test certificate used until the SignPath project is set up;
- the maintainer's steps to set it up.

The policy itself is summarised in the [README](../../README.md#code-signing-policy).

## What is signed

| File | Signed | Why |
|---|---|---|
| `bin\cstar.exe` (in the setup and the zip) | yes | cstar's own program |
| `pathedit.exe` (the setup's PATH helper, `tools/dist/windows/pathedit.c`) | yes | cstar's own program |
| `cstar-<v>-windows-x64-setup.exe` | yes | what people download and run |
| `toolchain\` (clang, lld and the MinGW-w64 files from [llvm-mingw](https://github.com/mstorsjo/llvm-mingw)) | no | upstream binaries, shipped as released; SignPath Foundation signs only a project's own files |
| `uninstall.exe` | no | the setup writes it at install time; signing it needs NSIS's `!uninstfinalize` and a third signing round (not done yet) |
| the Linux `.deb` and `.tar.gz` | no | their integrity comes from `SHA256SUMS`; there is no signed apt repository yet |

## How CI signs

Signing happens in CI only, on GitHub-hosted runners, from the public
repository; nobody signs on their own machine. The job `dist` in
`.github/workflows/ci.yml` signs in two rounds. The order matters:
- NSIS compresses what it packs, so the setup can't be opened and signed inside
  afterwards: its contents are signed before it's built.
- `SHA256SUMS` and the winget manifest hash the setup, so they're made after it
  is signed.

1. `make windows sdk build-win/pathedit.exe`.
2. **Round 1:** sign `build-win/sdk/bin/cstar.exe` and `build-win/pathedit.exe`.
3. `make dist` packs the signed files into the setup and the zip. Signing keeps
   each file's modification time, so make rebuilds nothing.
4. **Round 2:** sign `dist/cstar-<v>-windows-x64-setup.exe`.
5. `make sums`, then `make winget`.

Which signer is used:
- **With the repository secret `SIGNPATH_API_TOKEN`:** each round uploads its
  files as a workflow artifact and submits it with
  [`signpath/github-action-submit-signing-request`](https://github.com/SignPath/github-action-submit-signing-request).
  - The SignPath artifact configuration is `exes` for round 1 and `setup` for
    round 2.
  - The signing policy is `release-signing` on a `v*` tag and `test-signing`
    otherwise.
  - The job waits for SignPath and copies the signed files back in place.
  - A SignPath failure fails the job; nothing falls back to unsigned files.
- **Without the secret, on a `v*` tag** (a release before the SignPath
  project is set up): nothing is signed. A test signature would show up in
  Windows as untrusted, so the release is published unsigned. The job notice
  says so, and the install test checks that the files are unsigned
  (`-ExpectSigner unsigned`). cstar 0.4.0 is released this way; once the
  secret exists, the next tag is signed with no code change.
- **Without the secret, on a branch** (forks, pull requests, and this
  repository until the project is set up): `tools/dist/windows/sign-test.sh`
  signs the same files with a throwaway certificate, "cstar test signing (not
  trusted)".
  - It creates the certificate on the runner and deletes it after round 2.
  - The result is not trusted by Windows. It only proves on every push that
    the signing order works and that the signed setup still installs.

The job notice says which signer ran. `windows-install` then checks the
signatures (`tests/dist/test_windows_setup.ps1 -ExpectSigner`, check
`signatures`): the setup, the installed `cstar.exe` and the zip's `cstar.exe`
must be signed by the expected signer. With SignPath's release-signing policy
the signature must also be **Valid**.

The test signer runs locally too, on any Linux with `openssl` and
`osslsigncode` (`sudo apt-get install osslsigncode`):

<!-- no-run -->
```bash
key=$(mktemp -d)
tools/dist/windows/sign-test.sh key "$key"
tools/dist/windows/sign-test.sh sign "$key" build-win/sdk/bin/cstar.exe build-win/pathedit.exe
make dist
tools/dist/windows/sign-test.sh sign "$key" dist/cstar-*-windows-x64-setup.exe
tools/dist/windows/sign-test.sh verify "$key" dist/cstar-*-windows-x64-setup.exe
make sums winget
rm -rf "$key"
```

## Setting up SignPath (the maintainer's steps)

These need the maintainer's own accounts, so CI can't do them. SignPath's
terms, forms and screens can change: check each step against
[signpath.org](https://signpath.org) and
[SignPath's documentation](https://docs.signpath.io) when you do it.

1. **Check the requirements** of the SignPath Foundation and apply with the
   repository URL. They are, at the time of writing:
   - an OSI-approved license (cstar is MIT);
   - an actively maintained project whose releases are built from source in CI;
   - multi-factor authentication for everyone with write access to the
     repository and to SignPath;
   - a published code-signing policy: the
     [README section](../../README.md#code-signing-policy).
2. **Once accepted, create the project in SignPath:**
   - **Project:** slug `cstar`, linked to the GitHub repository as a *trusted
     build system* (SignPath's GitHub connector), so only builds from this
     repository's GitHub Actions can be signed.
   - **Artifact configuration `exes`:** a zip archive whose root holds
     `cstar.exe` and `pathedit.exe`, each signed with Authenticode.
   - **Artifact configuration `setup`:** a zip archive whose root holds one
     `cstar-*-windows-x64-setup.exe`, signed with Authenticode.
   - **Signing policies:**
     - `test-signing`, with SignPath's test certificate and no approval, for
       branch builds;
     - `release-signing`, with the SignPath Foundation certificate, approved by
       the maintainer, for `v*` tags.
3. **In the GitHub repository** (Settings → Secrets and variables → Actions):
   - the secret `SIGNPATH_API_TOKEN`: an API token of a SignPath CI user that
     may submit to both policies;
   - the variable `SIGNPATH_ORGANIZATION_ID`: your SignPath organization's ID;
   - the variable `SIGNPATH_PROJECT_SLUG`: `cstar`.
4. **Push a branch.** The `dist` job's notice should say "SignPath (test-signing
   policy)", and `windows-install` should show each file signed by SignPath's
   test certificate. A `v*` tag then goes through `release-signing`: approve
   it in SignPath, and `windows-install` expects "SignPath Foundation" with a
   Valid signature.

Until then, branch builds are signed with the test certificate only and
releases are not signed at all (cstar 0.4.0). Windows trusts neither:
SmartScreen warns before the setup runs.
