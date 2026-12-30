---
description: "cstar — milestone and phase structure"
type: Roadmap
about: "cstar"
---

# Roadmap: cstar

## Overview

From a Linux-only compiler called Pentest to cstar: a cross-platform SDK with native interop, a built-in
server, packages, GPU-accelerated AI and user-defined rules. Milestones are ordered by priority. Each one
unlocks the next:

- **The rename comes first** because it's cheapest now.
- **The SDK builds the platform layer** that everything after it depends on.
- **FFI makes calling libraries easy**, including CUDA, Vulkan, ONNX and sockets.
- **Packages ship before GPU work** so GPU libraries can be distributed as packages.
- **User-defined rules come last**: they're the hardest milestone and nothing depends on them.

## Milestones

| # | Version | Name | Phases | Status |
|---|---------|------|--------|--------|
| 1 | v0.3 | cstar Foundation | 1–4 | ✅ Complete (2026-11-17; released 0.3.0) |
| 2 | v0.4 | Cross-platform SDK | 5–10 | ✅ Complete (closed 2026-12-30; 0.4.0 tagged, never published; ships in 0.7.0) |
| 3 | v0.5 | Native Interop | 11–14 | ✅ Complete (closed 2026-12-30; all of SPEC §15; ships in 0.7.0) |
| 4 | v0.6 | Built-in Server & JSON | 15–19 | ✅ Complete (closed 2026-12-30; Linux and Windows CI green; ships in 0.7.0) |
| 5 | v0.7 | Package Manager | 20–22 | ✅ Complete (2026-12-27; Phase 23 deferred; Windows CI green 2026-12-29, run 52460550490; ships in 0.7.0) |
| 6 | 0.7.0 | Release 0.7.0 | 24–25 | 🚧 In progress (created 2026-12-29) |
| 7 | v0.8 | Tensors & Auto-GPU | 26–30 | 📋 Planned |
| 8 | v0.9 | AI Training | 31–34 | 📋 Planned |
| 9 | v0.10 | User-defined Rules | 35–38 | 📋 Planned |

## Current Milestone

**Release 0.7.0** (0.7.0)
Status: 🚧 In Progress (created 2026-12-29)
Phases: 1 of 2 complete

**Goal:** Ship everything built since 0.3.0 as one tested, published release, cstar 0.7.0: the Windows SDK and
installers (v0.4), C interop and memory (v0.5), JSON, TCP, the event loop, the HTTP server and the process
manager (v0.6), and packages (v0.7).

**Done when:**
- `cstar --version` prints `cstar 0.7.0`; CHANGELOG.md has its `[0.7.0]` section; SPEC and the docs describe
  0.7.0 as released (historical feature tags such as `(0.2.1)` stay).
- v0.4, v0.5 and v0.6 are closed in MILESTONES.md.
- The tag `v0.7.0` is on GitHub, CI's `release` job published the GitHub Release from the files it tested
  (unsigned), and the published files download, match `SHA256SUMS` and install.

| Phase | Name | Plans | Status | Completed |
|-------|------|-------|--------|-----------|
| 24 | Release readiness | 2/2 | ✅ Complete | 2026-12-30 |
| 25 | Publish 0.7.0 | 0/2 | Planning | - |

**Constraints** (your choices, 2026-12-29):
- No 0.4.0 release: the `v0.4.0` tag (`96bd795`) stays as history and is never moved or deleted.
- Unsigned: SmartScreen warns until SignPath Foundation is set up.
- Pushing, tagging and publishing only with your approval; `main` only fast-forwards.
- Not in this milestone: a package installed from a public server over https, the README.md/INSTALL.md rewrite
  around `cstar new`, the real VS Code check on Windows, the winget submission.

## Next Milestone

v0.8 Tensors & Auto-GPU (phases 26–30) follows the release.

## Phase Details

### Phase 24: Release readiness

**Focus:** Everything a release commit needs before it is tagged:
- version 0.7.0 (`kVersion`; the Makefile and package names follow), CHANGELOG.md's *Unreleased* becomes
  `[0.7.0]`;
- a version sweep: current-version statements and status notes in SPEC, the docs, INSTALL.md's file names and
  the winget manifests in the repo move to 0.7.0; historical feature tags stay;
- v0.4, v0.5 and v0.6 closed in the records (MILESTONES.md entries, archives);
- every gate green locally and in CI on the release candidate.

**Research:** Unlikely
**Plans:**
- [x] 24-01: cstar 0.7.0 — the version, the `[0.7.0]` CHANGELOG section, a version sweep (never-published
  labels become 0.7.0, your choice 2026-12-29), every local gate and the 0.7.0 packages — 2026-12-29
  (d8e59d1, 6c40bd5; make test 587/0, smoke 1786/0, docs 455/72/36, make windows sdk dist 0 warnings)
- [x] 24-02: v0.4, v0.5 and v0.6 closed in the records; the branch pushed with your approval and CI green on it
  — 2026-12-30 (20ea397 records; 24667bf fixes generated_c_warnings on Intel Xeon 6 runners; CI run 52678906223
  on 24667bf: 8/8 green)

**Result:** ✅ Complete 2026-12-30. cstar 0.7.0 is in the tree, v0.4–v0.6 are closed, and the release candidate
`24667bf` is on GitHub, green in every CI job: the portable Linux driver, the `.deb`'s glibc 2.34 check, the
Windows suite and the install tests on clean systems.

### Phase 25: Publish 0.7.0

**Focus:** The release itself: the gated release commit, `main` fast-forwarded to it, the annotated tag `v0.7.0`
(equal to `make print-version`) pushed with your approval, CI's `release` job publishing the GitHub Release from
the tested files (unsigned), and a check that the published files download, match `SHA256SUMS` and install.
**Research:** Unlikely
**Plans:**
- [ ] 25-01 (planned 2026-12-30): the dated release commit, gated here and in a fresh clone; `main`
  fast-forwarded and green; the annotated tag `v0.7.0` pushed with your approval; CI's release job publishes
- [ ] 25-02: the published files downloaded, checked against `SHA256SUMS`, installed and run on Linux and Windows

## Completed Milestones

<details>
<summary>v0.3 cstar Foundation — 2026-11-17 (4 phases, 11 plans; released as 0.3.0)</summary>

| Phase | Name | Plans | Completed |
|-------|------|-------|-----------|
| 1 | Dev environment & repo hygiene | 3/3 | 2026-11-04 |
| 2 | Rename to cstar | 5/5 | 2026-11-05 |
| 3 | Fix known issues | 2/2 | 2026-11-13 |
| 4 | Release v0.3.0 | 1/1 | 2026-11-17 |

Full phase details: [milestones/v0.3.0-ROADMAP.md](milestones/v0.3.0-ROADMAP.md); summary in
[MILESTONES.md](MILESTONES.md).

</details>

<details>
<summary>v0.4 Cross-platform SDK — 2026-12-30 (6 phases, 15 plans; 0.4.0 tagged, never published; ships in 0.7.0)</summary>

| Phase | Name | Plans | Completed |
|-------|------|-------|-----------|
| 5 | Platform layer in the driver | 2/2 | 2026-11-17 |
| 6 | Portable runtime | 2/2 | 2026-11-24 |
| 7 | Bundled C compiler and preview installers | 2/2 | 2026-12-07 |
| 8 | Program arguments and environment | 2/2 | 2026-12-08 |
| 9 | Cross-platform tests and CI | 2/2 | 2026-12-13 |
| 10 | Installers, legacy-name removal and the v0.4.0 release | 5/5 | 2026-12-15 |

Archive: [milestones/v0.4.0-ROADMAP.md](milestones/v0.4.0-ROADMAP.md)

</details>

<details>
<summary>v0.5 Native Interop — 2026-12-30 (4 phases, 7 plans; ships in 0.7.0)</summary>

| Phase | Name | Plans | Completed |
|-------|------|-------|-----------|
| 11 | Interop design | 1/1 | 2026-12-16 |
| 12 | C functions | 2/2 | 2026-12-18 |
| 13 | FFI: `extern` blocks | 2/2 | 2026-12-19 |
| 14 | Memory: `buffer` and process memory | 2/2 | 2026-12-19 |

Archive: [milestones/v0.5.0-ROADMAP.md](milestones/v0.5.0-ROADMAP.md)

</details>

<details>
<summary>v0.6 Built-in Server & JSON — 2026-12-30 (5 phases, 14 plans; ships in 0.7.0)</summary>

| Phase | Name | Plans | Completed |
|-------|------|-------|-----------|
| 15 | JSON parse and stringify | 2/2 | 2026-12-20 |
| 16 | Cross-platform TCP sockets | 2/2 | 2026-12-21 |
| 17 | Event loop | 2/2 | 2026-12-21 |
| 18 | HTTP server API | 2/2 | 2026-12-22 |
| 19 | Benchmarks, speed and a process manager | 6/6 | 2026-12-27 |

Archive: [milestones/v0.6.0-ROADMAP.md](milestones/v0.6.0-ROADMAP.md)

</details>

<details>
<summary>v0.7 Package Manager — 2026-12-27 (3 phases, 6 plans; ships in 0.7.0)</summary>

| Phase | Name | Plans | Completed |
|-------|------|-------|-----------|
| 20 | Manifest and lock file | 2/2 | 2026-12-27 |
| 21 | Add and install | 2/2 | 2026-12-27 |
| 22 | New projects and publishing | 2/2 | 2026-12-27 |
| 23 | Hosted registry and package security | – | Deferred |

Archive: [milestones/v0.7.0-ROADMAP.md](milestones/v0.7.0-ROADMAP.md)

</details>

## 📋 Planned Milestones

### v0.8 Tensors & Auto-GPU

**Goal:** Tensor math that automatically uses any available GPU, falling back to the CPU.
**Prerequisite:** v0.7 complete and released (Release 0.7.0)

| Phase | Focus | Research |
|-------|-------|----------|
| 26 | `tensor` type on the CPU, built on the existing SIMD vectors | Unlikely |
| 27 | GPU backend choice: ggml vs vendor libraries vs our own | Likely |
| 28 | Device detection and auto-pickup (CUDA, ROCm, DirectML, Vulkan, CPU), loaded at runtime | Likely |
| 29 | Auto-offload of loops the compiler proves safe (exact-results rule) | Likely |
| 30 | Running pre-trained models (ONNX Runtime) | Likely |

### v0.9 AI Training

**Goal:** Train neural networks in cstar on any GPU.
**Prerequisite:** v0.8 complete

| Phase | Focus | Research |
|-------|-------|----------|
| 31 | Autograd | Likely |
| 32 | Layers, loss functions, optimisers | Unlikely |
| 33 | Data loading, batching, model save/load, ONNX export | Likely |
| 34 | Training benchmarks vs PyTorch | Unlikely |

### v0.10 User-defined Rules

**Goal:** Users can extend the language, like Lisp.
**Prerequisite:** v0.9 complete

| Phase | Focus | Research |
|-------|-------|----------|
| 35 | Operator overloading (`__add__`, `__eq__`, …) | Unlikely |
| 36 | Decorators | Unlikely |
| 37 | Templates (compile-time substitution) | Likely |
| 38 | Macros (code that runs at compile time) | Likely |

## Backlog (unscheduled)

- Phase 23, deferred from v0.7 on 2026-12-27: a hosted registry, package signatures, `cstar publish`
- Generators and async/await (the v0.6 server was built without them)
- Inheritance, lambdas, multi-name `for a, b in …`, f-strings
- Standard library modules: `net`, `web`, `proc`, `parse` (SPEC §13)
- A direct LLVM backend (SPEC §13, Stage 2E)

---
*Roadmap created: 2026-11-04*
*Last updated: 2026-12-30 (Phase 24 complete; v0.4, v0.5 and v0.6 closed and archived)*
