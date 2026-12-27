# Building and testing

## Build

```bash
make              # build/cstar
make clean        # rm -rf build build-win dist   (all git-ignored; make recreates them)
make windows      # build-win/cstar.exe (see "Building cstar.exe for Windows")
make sdk          # build-win/sdk: cstar.exe + its bundled compiler (see "Building the Windows SDK")
make dist         # dist/: the Windows setup and zip, the Linux .deb and .tar.gz (see "Building the packages")
make test         # runs tests/run_tests.sh
```

Compiler flags are `clang++ -std=c++17 -Wall -Wextra -O2 -Isrc -Ibuild`, with
`-MMD -MP` dependency files so header edits rebuild what they should. The
driver links libstdc++ and libgcc statically, so `build/cstar` needs only
glibc; it does not link libcurl (the programs it builds do). The only
generated source is `build/runtime_embed.h`, produced by `build/embed`
(compiled from `tools/embed.cpp`). It embeds `runtime/cstar_rt.{c,h}`, the
precompiled runtime object `build/cstar_rt.o` and the build host's CPU
fingerprint (`build/cstar_rt.cpu`, written by `build/cpufp`: the cpuid feature
flags) — so **any edit to the
runtime rebuilds the object, the header and every translation unit that
includes it**, and changes the runtime-object cache key.

The precompiled object is what makes a first-ever `run`/`build` fast: `make`
pays the ~6 s `clang -std=c11 -O3 -march=native` runtime compile once and the
driver links the embedded object instead of recompiling the runtime for every
new program. Since that object is CPU-specific, the embedded fingerprint acts
as an ISA check: on a machine whose CPU reports different feature flags the
driver transparently falls back to compiling and caching the runtime locally.

`build/` holds only generated files and is git-ignored, so rebuilding never
shows up in `git status`.

## Building cstar.exe for Windows

A native Windows driver is in progress (v0.4). It is cross-built from Linux or
WSL with [llvm-mingw](https://github.com/mstorsjo/llvm-mingw); nothing is
installed on Windows itself.

1. Get the toolchain once (about 620 MB unpacked):

   ```bash
   V=20261104
   N=llvm-mingw-$V-ucrt-ubuntu-22.04-x86_64
   mkdir -p ~/toolchains && cd ~/toolchains
   curl -fLO https://github.com/mstorsjo/llvm-mingw/releases/download/$V/$N.tar.xz
   tar -xJf $N.tar.xz && rm $N.tar.xz
   ln -sfn ~/toolchains/$N ~/toolchains/llvm-mingw
   ```

2. Build:

   ```bash
   make windows      # build-win/cstar.exe
   ```

   The target compiles the same driver sources with `src/platform_win.cpp` in
   place of `src/platform_posix.cpp` and links statically: the `.exe` needs
   only Windows' own DLLs (`KERNEL32`, `SHELL32` and the Universal CRT of
   Windows 10 and later). It uses `~/toolchains/llvm-mingw` when present,
   otherwise `x86_64-w64-mingw32-clang++` from `PATH`; set `WINCXX=` to pick
   another compiler. `build-win/` is git-ignored, and `make clean` removes it
   too.

3. Test it through WSL interop: a `.exe` started from WSL runs as a real
   Windows process.

   ```bash
   build-win/cstar.exe --version
   build-win/cstar.exe check tests/cases/arithmetic.cst
   CSTAR_PATH='C:\libs' WSLENV=CSTAR_PATH build-win/cstar.exe check app.cst
   ```

   Run it from a folder under `/mnt/c` and pass relative paths: a Linux path
   such as `/mnt/c/...` means nothing to a Windows program. Environment
   variables reach it only when listed in `WSLENV`: a list such as `PATH`
   with `/l`, a single path with `/p`, which translate `/mnt/c/...` to
   `C:\...`. A variable whose value is empty is dropped: `X=""` does not
   reach Windows at all. A `.bat` file run with
   `/mnt/c/Windows/System32/cmd.exe /c <its Windows path>` also works.

What works so far:

- **Everything.** Every test program gives the same output, error text and exit
  code on Windows as on Linux, through `cstar.exe run` (see "Testing on
  Windows" below). `--version`, `--help`, usage errors and `check` match too.
- **The HTTP builtins use WinHTTP**, which is part of Windows, so nothing extra
  is installed. Requests and responses are byte for byte the same as Linux's
  libcurl (the `http_local` check). Only the error text of a failed connection
  is worded differently.
- **Absolute paths in messages are printed in Windows form**
  (`C:\...\lib\toolkit.cst`).
- **The runtime's Windows layer** is `runtime/cstar_rt_win.c`, which
  `cstar_rt.c` includes last and only on Windows. It provides binary standard
  streams, a UTF-8 console while the program runs, UTF-8 paths in `open()`,
  64-bit file offsets and the clocks.
- **The Windows path, cache and output rules** ([CLI](../guide/cli.md#on-windows)):
  `\` or `/`, drive letters, `;` in `CSTAR_PATH`, `%LOCALAPPDATA%\cstar`,
  `<name>.exe`.
- **A bundled compiler:** the Windows SDK folder carries its own clang
  (below), so `run` and `build` need nothing on `PATH`. A `cstar.exe` outside the
  SDK layout needs an llvm-mingw `clang` on `PATH`. Without either, it stops
  with the same message as on Linux and leaves no scratch folder behind.

### Building the Windows SDK

The SDK is one self-contained folder, `build-win/sdk/`:

| Path | What |
|---|---|
| `bin\cstar.exe` | the driver (`make windows`) |
| `toolchain\` | llvm-mingw's Windows-hosted clang, trimmed to x86-64 C |
| `README.txt`, `LICENSE.txt` | for the people who receive it |

`cstar.exe` uses `..\toolchain\bin\clang.exe` from its own folder when it
exists, and otherwise `clang` on `PATH` (SPEC §10). Nothing needs to be on
`PATH` and nothing is installed. Building it:

1. Get llvm-mingw's Windows-hosted release once (191 MB). Extract it in WSL;
   nothing goes onto Windows:

   ```bash
   V=20261104
   mkdir -p ~/toolchains/dl && cd ~/toolchains/dl
   curl -fLO https://github.com/mstorsjo/llvm-mingw/releases/download/$V/llvm-mingw-$V-ucrt-x86_64.zip
   cd ~/toolchains && python3 -m zipfile -e dl/llvm-mingw-$V-ucrt-x86_64.zip .
   mv llvm-mingw-$V-ucrt-x86_64 llvm-mingw-win
   ```

2. Build:

   ```bash
   make sdk          # build-win/sdk (TOOLCHAIN_WIN= points at another llvm-mingw tree)
   ```

**The toolchain is trimmed** by `tools/sdk/make-toolchain.sh`, which copies only
what compiling and linking x86-64 C needs, in llvm-mingw's layout:

- `clang.exe`: llvm-mingw's launcher, which adds the target options and runs
  `clang-23.exe`;
- `ld.lld.exe` and the DLLs both import (`libLLVM-23`, `libclang-cpp`, `libc++`,
  `libunwind`);
- the MinGW-w64 C headers;
- clang's own headers and the x86-64 builtins;
- the x86-64 CRT and import libraries;
- the licences.

The other targets, libc++, Python, lldb, clangd and the other tools are left
out.

| | Size |
|---|---|
| llvm-mingw zip | 191 MB |
| Unpacked | 738 MB |
| Trimmed | 300 MB |
| Trimmed, zipped | 74 MB |

Measured on this project's development machine with the trimmed compiler:

| Run | Time |
|---|---|
| A first program on a clean machine (it compiles the runtime once) | 1.5 s |
| A new program afterwards | 0.16 s |
| A program run before | 0.04 s |

The whole suite passes with it, as it does on Linux.

### Testing on Windows

```bash
make test-windows               # from WSL, in a checkout under /mnt/<drive>
make test-windows TEST_JOBS=8   # cases in parallel (default 4)
```

The same harness also runs **natively in Git Bash** on Windows (Git for
Windows' shell, which GitHub's Windows runners use too), with no WSL and no
`make`. It needs a built `build-win/sdk/`, for example copied from a WSL build
or downloaded from CI:

```bash
bash tests/run_tests_windows.sh -j 4
```

The harness finds out where it runs by itself. From WSL, the environment
reaches Windows through `WSLENV`. In Git Bash, it is passed directly, with
paths in Windows form. A check that cannot run reports `SKIP`. Today that is
only the HTTP check, on a machine without Python, such as this project's
Windows PC, where nothing is installed. Under CI (`CI=true`) a skip fails the
run. The throw/catch timing compares with Linux only from WSL, where a Linux
`build/cstar` is at hand.

A few cases write scratch files under `/tmp`, as they do on Linux. A Windows
program reads `/tmp/x` as `\tmp\x` on the current drive, so the harness creates
that folder on the checkout's drive when it is missing, and removes it at the
end. GitHub's runner, for example, checks out to `D:` and has no `D:\tmp`.

Nothing in the suite can wait for ever. A `cstar.exe` that runs for more than
120 seconds is ended, and its case fails with `still running after 120 s`. The
background-program checks (`pm_win_*`) have 5 minutes together. One that has no
result by then fails with the last commands it ran, and its apps are deleted.

`make test-windows` builds the SDK. `tests/run_tests_windows.sh` then runs every
`tests/cases/*.cst` through `build-win/sdk/bin/cstar.exe run` as a real Windows
process, with the same sidecar rules as `make test`. Only Windows' own folders
are on `PATH`, so the SDK's bundled compiler is the only one there is. Before
the cases it builds the extern test library as `tests/cases/lib/ffi/cstest.dll`
with the SDK's `clang.exe` (`tests/ffi/build.sh --dll`); a failed build stops the
run with exit 1. It also checks that stderr never contains a CR byte. It then
runs end-to-end checks of the Windows run path:

- with the SDK's compiler hidden, a program run before still starts from the
  cache, and a new one gets the missing-compiler message and exit code 1;
- a run that cannot cache, leaving `%TEMP%` empty;
- `build`, then the `.exe` run directly;
- an uncaught error's `file:line` message and exit code 1;
- a `%TEMP%` path with non-ASCII characters;
- the HTTP builtins, through WinHTTP, against the `http_local` check's echo
  server (running in WSL, reachable from Windows at `127.0.0.1`). The output
  must equal the same `tests/http/expected.out` as on Linux.
- `tcp_winsock`: the `tcp_python` check through `cstar.exe` (SPEC §5.11.12).
  4 MiB go each way on `127.0.0.1` between a Windows cstar program and Python's
  socket module (`tests/tcp/peer.py`): `tests/tcp/client.cst` against a
  Python echo server, then a Python client against `tests/tcp/server.cst`.
  Every side gives up after 20 seconds. Without Python the check is skipped.
- `loop_winsock`: the `loop_python` check through `cstar.exe`: the event loop
  (`WSAPoll`, SPEC §5.11.13) serving 50 concurrent Python clients. Without
  Python the check is skipped.
- `pm_win_detach`, `pm_win_crash`, `pm_win_stop`, `pm_win_restart`,
  `pm_win_follow`: background programs (SPEC §10.1), `tests/pm/run_windows.sh`;
  `pkg_path`, `pkg_errors`, `pkg_isolation`, `pkg_lock`, `pkg_changed`, `pkg_lock_errors`,
  `pkg_install`, `pkg_versions`, `pkg_hostile`, `pkg_install_errors`, `pkg_add`, `pkg_add_errors`,
  `pkg_new`, `pkg_new_errors` (need Git for Windows):
  packages (SPEC §16), `tests/pkg/run.sh`.
  `cstar enable` changes the user's registry, so only the setup's install test
  runs it;
- `http_winsock`: the `http_python` check through `cstar.exe`: the HTTP server
  (SPEC §5.11.14) and its static files against Python's `http.client`, with
  the same expected output as on Linux. The client is told `windows`, so it
  skips the links and the unreadable file, which only the Linux check tests.
  Without Python the check is skipped.
- `tcp_localhost_win`: a `tcp_connect("::1", …)` to a listener on `127.0.0.1`
  only must be refused, and `tcp_connect("localhost", …)` must try `::1` first
  and then connect to `127.0.0.1`. Linux refuses at once; Windows first retries
  the SYN. The program times both calls itself with `clock()`, and the
  end-to-end summary line ends with the two times, so CI's public notice shows
  them.
- `args()` and `env()`, through `cstar.exe run` and a built `.exe` (the
  `argenv_utf8` check). The output must equal `tests/argenv/expected.out`, as
  on Linux. `tests/argenv/run_windows.ps1` sets the variables inside Windows,
  one of them empty, and passes a raw command line, because WSL would drop the
  empty variable.
- `extern_dll_search` (SPEC §15.4 "Search"): `tests/winext/search.cst`, built
  with the test library next to it as `winsearch.dll`, loads it from any
  current folder; a copy of the `.exe` without the DLL fails with the exact
  names tried although the DLL is in the current folder and in a folder first
  on `PATH`; and `cstar.exe run` does not find a DLL next to the source.
- `extern_retry_win`: `tests/winext/retry.cst` fails to load `./r.dll`, copies
  the library there itself, and loads it at the second call. The first error
  must name the resolved path, written with `\` only.
- `extern_cache_win`: `tests/winext/tag.cst` in two folders, each with its own
  `lib/cstest.dll`, run with one shared cache, prints each folder's tag.
- `procmem_other_win`, `procmem_denied_win`, `procmem_gone_win`: the Linux
  `procmem_` checks with `target.exe` built by the SDK's clang. A same-user
  process opens without any `allow`; the refused process is System (pid 4);
  a process that has exited gives `no process with id <pid>` or, while a
  handle to it is still open somewhere, `cannot read …` (SPEC §15.6).

Finally it prints an in-program throw/catch timing next to Linux, for
information. The run takes well under a minute. The cache and `%TEMP%` are
private to the run, under `build-win/test-run/`.

**Two things to know when timing Windows programs:**
- **The first run of a newly written `.exe` is slow.** Windows Defender scans it
  first, which takes up to about a second. Time inside the program with
  `clock()`, or after a warm-up run.
- **Allocation-heavy code runs about 3× slower than on Linux.** Windows' C
  library allocator is slower than glibc's. Arithmetic runs at the same speed.

## Building the packages

`make dist` writes the files people install (the
[INSTALL.md](../../INSTALL.md) says how) to `dist/`, which is
git-ignored. Every name comes from the version string in `src/main.cpp`:

| File | Made by | What it holds |
|---|---|---|
| `cstar-<v>-windows-x64-setup.exe` | `makensis` with `tools/dist/windows/cstar.nsi` | the SDK folder (`make sdk`), installed per user |
| `cstar-<v>-windows-x64.zip` | `python3 -m zipfile` | the SDK folder under one top folder |
| `cstar_<v with ~>_amd64.deb` | `tools/dist/linux/make-packages.sh` (`dpkg-deb`) | `/usr/bin/cstar`; depends on glibc, `clang` and the libcurl headers |
| `cstar-<v>-linux-x86_64.tar.gz` | the same script | `bin/cstar`, `install.sh`, `README.txt`, `LICENSE.txt` |
| `SHA256SUMS` | `sha256sum` | the checksums of the four |

`make dist-windows` and `make dist-linux` build one side each. The tools come
from apt, in WSL or on Linux:

```bash
sudo apt-get install nsis p7zip-full debootstrap python3-yaml osslsigncode
```

**The same packages under another version.** `VERSION` and `DIST` can be
overridden: `make dist-windows dist-linux VERSION=0.3.99-upgradetest DIST=dist-old`
writes the same packages, renamed and versioned 0.3.99-upgradetest, which the
install tests upgrade from (below). Only a version ending in `-upgradetest`
may carry a driver that reports another version.

**winget manifests.** `make winget` (after `make dist-windows`) writes the
three manifests winget needs for the setup (`tools/dist/winget/make-manifests.py`,
format 1.9.0) to `dist/winget/manifests/c/cstar/cstar/<v>/`. They name the
setup at `$(WINGET_URL)/<setup file>`; the default `WINGET_URL` is the GitHub
release `v<v>`, where the release pipeline will publish it. The target then
runs `tests/dist/check_winget_manifests.py --self-test`, which checks the
manifests against the setup:
- the hash and the file name;
- the identifiers and the version;
- the values that must match `cstar.nsi`: nullsoft, per user, `/S`,
  `ProductCode` `cstar`, the Apps entry, exit codes 2 and 3.

The self-test then makes sure five corrupted copies each fail. `dist/winget/`
is not in `SHA256SUMS`.

`p7zip-full` lists the setup program's contents (`7z l`); `debootstrap` builds
the portable Linux driver (below).

**The Windows setup program:**
- It installs for the current user only (`RequestExecutionLevel user`; no
  administrator prompt), by default into `%LOCALAPPDATA%\Programs\cstar`.
- **PATH:** "Add cstar to PATH" (on by default) calls
  `tools/dist/windows/pathedit.c`. It edits `HKCU\Environment\Path` keeping the
  value type (`REG_EXPAND_SZ`) and every other entry byte for byte, with no
  length limit. NSIS strings stop at 1024 characters, and PowerShell would
  rewrite the value as `REG_SZ`.
- **Its own uninstaller** (in Settings → Apps) removes exactly what was
  installed: the files, the PATH entry if the setup added it, its registry keys
  and the program cache.
- **Folders it refuses:** one that already holds other files, or a path longer
  than 150 characters.
- **Upgrades:** installing over an earlier install upgrades it in place: `bin\`
  and `toolchain\` are replaced whole, so no file of the older version stays.
  If the earlier install is in another folder, that one is uninstalled first.
  While `cstar.exe`, `clang.exe` or `ld.lld.exe` runs from either folder (a
  running program can't be replaced), the setup changes nothing. It offers
  Retry/Cancel, or exits with code 3 when silent.
- **Silent use:** `setup.exe /S [/D=<folder>]` and `uninstall.exe /S`. Exit
  codes: 0 installed, 2 the folder can't be used, 3 cstar is running.
- **Signed** in CI: `cstar.exe` and `pathedit.exe` before packing, the setup
  after it ([Code signing](code-signing.md)). Until the SignPath project exists
  this uses a test certificate, so SmartScreen still warns.

**The Linux driver for the packages.** A driver needs the glibc of the system
it was built on. Linking libstdc++ statically removes the libstdc++
requirement, but on Ubuntu 24.04 that libstdc++ itself calls glibc 2.35–2.38
functions, so `build/cstar` built there needs glibc 2.38. To make packages that
also run on Ubuntu 22.04 and Debian 12, build the driver on Ubuntu
22.04 with `tools/dist/linux/build-portable.sh`. It needs root, and the network
the first time:

```bash
sudo tools/dist/linux/build-portable.sh /root/cstar-jammy build/jammy/cstar
make dist LINUX_CSTAR=build/jammy/cstar
```

The script creates a minimal Ubuntu 22.04 with `debootstrap` (once), installs
clang, make and the libcurl headers in it, and builds the working tree's
sources there. `make-packages.sh` reads the glibc version the driver needs from
the binary and writes it into the `.deb`'s `Depends` and the README, so a
package never claims less than it needs: glibc 2.34 for the jammy-built
driver.

CI does the same in an `ubuntu:22.04` Docker container instead of a chroot
(job `dist` in [Continuous integration](#continuous-integration)): it copies
the checkout into the container, runs `make build/cstar` with clang 14 and
gives `make dist` that driver.

**How the packages were tested** (0.4.0-preview.1):
- **The setup program** was tested on Windows 11, with a folder name holding a
  space and an accented letter:
  - silent install, then the files, the Apps entry and the PATH entry;
  - a new terminal that finds `cstar` through PATH: `run`, `build`, and the
    `.exe` run;
  - installing again over it (no second PATH entry);
  - uninstall: everything gone, and the user PATH byte-identical to the backup
    taken before.
- **`pathedit.exe`** was tested on its own, against a throwaway registry key.
- **The `.tar.gz`:** `install.sh` into a prefix, then `run` and `build`, then
  `--uninstall`.
- **The `.deb`:** installed with apt on a clean Ubuntu 22.04 (a `debootstrap`
  chroot). apt pulled in clang 14 and the libcurl headers, every
  `tests/cases` program gave its expected output, and `apt purge` left nothing.

### Install tests for the packages

These checks are now scripted in `tests/dist/`, and CI runs them on every push
(jobs `linux-install` and `windows-install`). Each check prints `PASS <name>`
or `FAIL <name>` with indented details, then a summary line. Each script exits
0 only when every check passed.

| Script | Checks |
|---|---|
| `test_linux_packages.sh <dist> [<old dist>]` | the `.deb`: apt install (pulls in clang and the libcurl headers) over the older `.deb` (`deb_upgrade`: dpkg lists the new version), `--version`, the whole suite through `/usr/bin/cstar`, purge; the `.tar.gz`: `install.sh --prefix` over the older tarball's install (`tgz_upgrade`: only `bin/cstar` left), `run` and `build`, `--uninstall` |
| `test_windows_setup.ps1 -Setup <exe> -Sdk <folder> -Zip <zip> [-OldSetup <exe>] [-ExpectSigner <subject>]` | upgrades from the older setup: into another folder (`upgrade_other_folder`: the old folder and its PATH entry gone), into the same folder with stray files planted (`upgrade_same_folder`: files equal to the SDK), while `cstar.exe` runs (`upgrade_while_running`: exit 3, nothing changed, then success), then uninstall (`upgrade_cleanup`); then the setup: silent install, the Authenticode signer of the setup, the installed and the zipped `cstar.exe` (`signatures`, with `-ExpectSigner <subject>`) into a folder whose name has a space and an accented letter, files equal to the SDK, the Apps entry, the PATH entry, `--version`/`run`/`build` from a terminal that takes PATH from the registry, the VS Code extension's CLI lookup finding the installed `cstar.exe` (`extension_finds_cli`), reinstall, an enabled app started by the command of the `Run` registry value (`apps_at_logon`), uninstall (the apps' data stays), the user PATH equal to the snapshot taken first; the zip: one top folder, files equal to the SDK |

The older packages come from `make dist-windows dist-linux VERSION=0.3.99-upgradetest DIST=dist-old`
(above). Without them the upgrade checks print `SKIP`, which fails the run
under `CI=true`. Both scripts install software and change the system, so run
them only on a throwaway system:
- **The Linux script** must run as root, in a checkout with no `build/` of its
  own, because it points `build/cstar` at the installed driver. Use a fresh
  container (`docker run --rm -v "$PWD:/src" ubuntu:22.04`, then copy `/src`
  elsewhere first) or a chroot like the one `build-portable.sh` makes.
- **The Windows script** installs for the current user and edits the user PATH,
  so run it in a VM or on a CI runner. It refuses to start if cstar is
  installed. If the user PATH does not match its snapshot at the end, it writes
  the snapshot back and fails.

## The test suite

```bash
make test         # or: bash tests/run_tests.sh
```

Current size: **586 checks = 530 program cases + 56 extra checks**. A full run
takes about 30–70 seconds (measured), because every case is a real compile
(`clang -O3 -march=native`) and run.

### How a case works

`tests/run_tests.sh` runs `build/cstar run tests/cases/<name>.cst` for every
case, with stdin taken from `<name>.in` if present, else `/dev/null` (so
`input()` can never hang the harness), and checks:

| Sidecar | Meaning |
|---|---|
| `<name>.out` | **required** — expected stdout, compared byte-for-byte |
| `<name>.err` | optional — every non-empty line must appear as a **substring** of stderr; if the file is absent, stderr must be **empty** |
| `<name>.exit` | optional — expected exit code (default `0`) |
| `<name>.in` | optional — stdin |

Because `.err` matching is by substring, **quoted error messages in the SPEC are
normative**: change the wording and cases fail.

Before the cases, the harness builds the extern test library: `tests/ffi/build.sh`
compiles `tests/ffi/cstest.c` (`clang -shared -fPIC -O2 -Wall -Wextra -Werror`)
into `tests/cases/lib/ffi/libcstest.so`, which is git-ignored and removed by
`make clean`. A failed build stops the harness. To run an `ext_` case on its
own, build the library once first:

```bash
bash tests/ffi/build.sh
build/cstar run tests/cases/ext_types.cst </dev/null | diff tests/cases/ext_types.out -
```

`build.sh [out-dir]` writes elsewhere, and `CST_TAG=n` sets what `cst_tag()`
returns (the `extern_cache` check builds two libraries that differ only there).
`build.sh --dll` writes `cstest.dll` instead, with `-shared` and no `-fPIC`; `CC`
names a Windows-targeting clang, and a compiler that is a `.exe` gets its paths in
Windows form (the Windows harness uses this with the SDK's `clang.exe`).

Fifty-four extra CLI-level checks follow the cases:

| Check | What it proves |
|---|---|
| `check_valid` | `check` on a good file is silent, exit 0 |
| `check_error` | `check` on a bad file exits non-zero |
| `build_roundtrip` | `build`, then run the binary directly |
| `cst_extension` | `.cst` works with `run`, the bare form, and `build script.cst` → `./script` |
| `legacy_extensions_rejected` | `.pen` / `.pent` (removed in 0.4) are a usage error with a rename hint for `run`, the bare form, `build` and `check`; `.pentest` is rejected without the hint |
| `no_sha256sum` | caching works with no `sha256sum` on `PATH`: the second run, with not even `clang` on `PATH`, is served from the cache (built-in SHA-256) |
| `check_imports_valid` | a multi-file program checks clean |
| `check_imports_strict` | `check` rejects a broken declaration that `run` would prune |
| `no_legacy_alias` | make has no `build/pentest` rule any more, and `cstar --version` names cstar |
| `index_entry` | `run` / `check` / `build` without a file use `./index.cst` |
| `module_path` | `$CSTAR_PATH` is searched; `$PENTEST_PATH` and `.pen`/`.pent`/`__init__.pen` modules are not |
| `text_build_grow` | a function that builds text and returns it gets the in-place append in the generated C; an alias kept between appends does not (known issue #9) |
| `cacheless_cleanup` | a `run` that cannot cache (an unusable cache dir) gives a cached run's output and exit code and leaves `$TMPDIR` empty (known issue #8) |
| `sha256_builtin` | the built-in SHA-256 (`src/sha256.cpp`) passes the FIPS 180-4 vectors and matches `sha256sum` on random buffers of every length 0–300 and around 64 KiB and 1 MiB |
| `http_local` | the HTTP builtins against a local echo server (`tests/http/echo_server.py`, needs `python3`). It covers headers, POST bodies, a `None` body, a 404, an unfollowed redirect, a UTF-8 body, a 300 KB body and a closed port. The output must equal `tests/http/expected.out`, the same file the Windows run is held to. Data is piped into stdin, which a `None` body must never send |
| `tcp_python` | the TCP builtins against Python's `socket` module (`tests/tcp/peer.py`, needs `python3`): 4 MiB each way on 127.0.0.1, the cstar client (`tests/tcp/client.cst`) against a Python echo server, then a Python client against the cstar echo server (`tests/tcp/server.cst`). Each side gives up after 20 seconds |
| `loop_python` | the event loop against 50 concurrent clients (`tests/loop/clients.py`, needs `python3`): `tests/loop/server.cst` echoes on the loop, each client sends 64 KiB in random pieces, and the check passes only on `50 ok` and the server's `cstar loop server 50 3276800`. The server gives up after 20 seconds and is killed in every branch (SPEC §5.11.13) |
| `http_python` | the HTTP server against Python's `http.client` (`tests/httpserver/client.py`, needs `python3`): `tests/httpserver/server.cst` serves an `http_app`; the client makes 1 000 requests on 20 keep-alive connections and runs a fixed script of edge cases (404, 405, HEAD, 204, 301, 500, HTTP/1.0, pipelining, `Expect: 100-continue`, 400, 413, 431, 501, 505), then the static files of a folder it fills with a fixed modification time (types, `index.html`, 301, `Last-Modified`, 304, a 1 MiB file, `..` and links out of the folder, an unreadable file as a non-root user → 403), comparing every status, header and body. It passes only on `http ok`, the server's `cstar http server 1008` and exactly one stderr line, from the handler that raises on purpose. The server stops after `GET /stop`, gives up after 20 seconds and is killed in every branch (SPEC §5.11.14) |
| `argenv` | `args()` and `env()` see real arguments and environment variables through both `run` and `build` |
| `header_cache` | local C headers key the run cache (SPEC §15.3): editing a header reached through a nested `#include "…"`, then the header the program names, recompiles and changes the output each time; an unchanged rerun is served from the cache |
| `source_path_cache` | the entry path as given keys the run cache (SPEC §14.7): the same failing text run as `t.cst`, then `a/t.cst`, prints its own path each time (the 12-02 driver printed `t.cst` twice), and the reruns are cache hits |
| `extern_cache` | resolved relative `extern` library paths key the run cache (SPEC §14.7, §15.4): one `prog.cst` text in two folders, each next to a test library with another `cst_tag()`, prints its own folder's tag on every run; a `build` run from `/` still loads its folder's library |
| `extern_retry` | a failed library load is retried at the next call (SPEC §15.4): the program gets an `OSError`, copies the library into place itself, and the second call succeeds |
| `procmem_other` | another process's memory (SPEC §15.6): `tests/procmem/target.c` (built with `clang`) allows any reader (`PR_SET_PTRACER_ANY`) and prints its pid and the address of an int64; `tests/procmem/peek.cst` (built with `cstar`) reads its 8 bytes and writes 42 there, and the target then reports 42 |
| `procmem_denied` | `proc_open` of a target that allows nothing raises `permission denied for process <pid>`: as root, peek runs as `nobody` (`setpriv`); otherwise Yama's `ptrace_scope` ≥ 1 refuses it. A non-root run with `ptrace_scope` 0 cannot be refused and reports SKIP, which fails the run under `CI=true` |
| `procmem_gone` | a target that has exited and been waited for: `no process with id <pid>` |
| `clang_avx10_quiet` | no compile prints a warning about the CPU (SPEC §10): a `clang` shim first on `PATH` appends `-mavx512f -mavx10.1-256`, so any x86-64 host looks to clang 18 like an AVX10 CPU (Intel Xeon 6), and `cstar build` must exit 0 with empty stderr. A clang that cannot print that warning at all (clang 14) passes without the build |
| `pkg_path`, `pkg_errors`, `pkg_isolation`, `pkg_owner` | packages in local folders (SPEC §16), `tests/pkg/run.sh`: imports from several current folders, every message of §16.3 with its line and column, what a package can't reach, and another user's `cstar.toml` (needs root or `sudo`). The first three run on Windows too |
| `pkg_lock`, `pkg_changed`, `pkg_lock_errors` | packages from git (SPEC §16.6, §16.7), also on Windows: `tests/pkg/install.py` puts them into a cache of the check and writes `cstar.lock`, with its own code for both formats. Imports, every kind of changed package, every message |
| `pkg_install`, `pkg_versions`, `pkg_hostile`, `pkg_install_errors`, `pkg_add`, `pkg_add_errors` | `cstar install` and `cstar add` (SPEC §16.9, §16.10), also on Windows, `tests/pkg/git_checks.sh`: git repositories made on the spot and used through `file://`, never the network. `tests/pkg/hostile.py` writes git objects by hand for packages that must be refused (links, `..`, names Windows can't store, too large). On Linux a stand-in for `git` first on `PATH` changes files while `cstar add` works: a saved `cstar.toml`, a `cstar.lock` that can't be replaced |
| `pkg_new`, `pkg_new_errors` | `cstar new` (SPEC §16.11), also on Windows: the command that it prints is run as printed, and a new package is published with git and used by another project, also from a cloned repository with files of its own. Every message, with the folder compared before and after: files, folders and links that are in the way, and an error at the last file (Linux) |
| `pm_*` (twelve checks) | the background-program commands (SPEC §10.1) with real processes, `tests/pm/run.sh` (needs `ps`, `setsid` and `python3`): `pm_detach` (a server outlives its killed session), `pm_crash`, `pm_give_up`, `pm_stop` (a program that ignores `SIGTERM`), `pm_restart` (a source that does not compile), `pm_logs`, `pm_follow` (26 MB across two rotations), `pm_names`, `pm_parallel` (commands at the same time), `pm_damaged` (broken state files), `pm_boot` (enabled apps start from the systemd unit's own command) and `pm_boot_errors`. The last two put recording stand-ins for `systemctl` and `loginctl` on `PATH`, so they don't change the login setup of the machine. They mostly wait, so they run beside the cases and are reported last. Each has its own `XDG_STATE_HOME` and fails if a process is left. Alone: `mkdir -p /tmp/pm && bash tests/pm/run.sh build/cstar /tmp/pm pm_stop`. Windows has its own: `pm_win_*`, `tests/pm/run_windows.sh` |

### Isolation

The harness sets a private `XDG_CACHE_HOME` and a private scratch directory for
each run and removes both on exit, so a green run can never be an artefact of a
warm cache, and no `/tmp/cstar-*` litter should remain after a run.

### Case naming

Names are a prefix plus a topic; error cases start with `err_`.

| Prefix | Area |
|---|---|
| `rt_` | **uncaught runtime errors**: tiny programs that fail at exactly one operation, with the message in `.err` and exit code `1` (largest family) |
| `cf_` | control flow (`if`, `while`, `for`, `switch`, truthiness, ternary, short-circuit) |
| `bi_` | builtins (core and Python-parity), incl. `bi_py_*` |
| `col_` | collections and their literals/indexing/iteration/display |
| `fn_` | functions, defaults, named arguments, closures |
| `cls_`, `exc_`, `gc_` | classes, exceptions, garbage collection (Stage 2C) |
| `varq_`, `xvar_` | cross-scope `variable.` access |
| `imp_` | modules/imports; fixtures they import live in `tests/cases/lib/` |
| `cfn_`, `ext_`, `ptr_`, `proc_` | native interop (SPEC §15): C functions, `extern` blocks (they call the test library `tests/ffi/cstest.c` and libc/libm), `ptr` values, process memory (`proc_` cases open their own process; `tests/cases/lib/proctest.h` holds their C helpers); `rt_ext_*`, `rt_proc_*`, `gc_ext_*` and `gc_proc_*` are their uncaught-error and collector cases |
| `des_`, `sl_`, `meth_`, `mem_`, `txt_`, `jn_`, `sw_`, `ops_`, `comp_`, `scope_`, `nint_`, `doc_` | destructuring, single-line suites (`sl_`), builtin methods, membership, text/bytes, comma-join, `switch`, operators, comparison, scope, native-int lane edge cases, the four canonical design examples (slicing lives under `col_slice_*`) |
| `err_*` | compile-time and runtime failures, with `.err` and `.exit` sidecars |

### Adding a test

1. Write `tests/cases/<name>.cst` (start with a one-line comment saying what it
   proves and which SPEC section it exercises, as many existing cases do).
2. Run it and **review** the output before accepting it:
   `build/cstar run tests/cases/<name>.cst > tests/cases/<name>.out`.
3. For a failing program also write `<name>.err` (the message substrings) and
   `<name>.exit` (`1`).
4. `make test`.

Never make a failing test pass by loosening it: a failing case is a signal about
the compiler, or about the contract — in which case update the contract first.

### Stress-testing the collector

A value that is not rooted at a safe point usually survives by luck: the
collector rarely runs at exactly that moment. After a change to the collector,
the allocator or what the generator roots, run the cases under three scratch
builds that take the luck away. Make each one in its own copy of the
repository, never in the working tree:

| Build | Change in the copy |
|---|---|
| collect after every 64 KiB | in `runtime/cstar_rt.c`, set the initial `cs_gc_limit` to `65536u` and replace the two lines at the end of `cs_gc_collect_full` that set it with `cs_gc_limit = cs_gc_bytes + 65536u;` |
| collect at every safe point | the same two places, with `0u` |
| AddressSanitizer | add `-fsanitize=address -fno-omit-frame-pointer` to `RT_CFLAGS` in the `Makefile` and to `kClangFlags` in `src/main.cpp`; run with `ASAN_OPTIONS=detect_leaks=0` |

Compare each build with the normal one (`tools/ab/run.py`,
[benchmarking](benchmarking.md#ab-two-drivers)):

```bash
python3 tools/ab/run.py --a build/cstar --b COPY/build/cstar --cases --timeout 60
```

* An AddressSanitizer build poisons the payload of every free slot in the
  small-block pages, so a use after a sweep is reported at once.
* `gc_collect`, `gc_closures` and `gc_buffer_stable` print whether `collect()`
  found anything (`collect() > 0`), so those lines differ under the
  every-safe-point build: the garbage is already gone.
* The every-safe-point build is very slow on programs that keep many objects
  (`gc_size_classes` and `gc_ext_ptr` pass 60 seconds). Judge those by the
  64 KiB build.

### Regression cases from the documentation pass

The bugs the documentation pass reproduced each landed with a regression case:
`try_multi_named.cst` (multi-clause `except` — every clause after the first),
`bi_py_parse_catch.cst` + `rt_bi_parse_finally.cst` (caught `int()`/`float()`
parse errors, `finally` on the unwind edge), `bi_py_format_group.cst`
(right-counting thousands grouping and `","` after a width, outputs identical
to Python), and the CLI check (e) `no_sha256sum` (a `PATH` without
`sha256sum` disabled caching instead of killing the driver with SIGPIPE;
since v0.4 the hash is built in and the check proves caching still works).
The GC text-liveness fix followed the same pattern — one case per defect
(`gc_text_liveness.cst`). The next bug fixed should land the same way — a
case per defect, with outputs cross-checked against Python where parity
applies.

## The editor extension's tests

```bash
node editors/vscode/test/smoke.js     # 1786 checks; needs only node
```

See [editor extension](editor-extension.md).

## Verifying the documentation

Code samples in the guides are meant to be *executed*. The convention and the
checker are described in the [documentation guide](documentation-guide.md).

## Continuous checks to run before a change lands

* `make && make test` — green.
* `node editors/vscode/test/smoke.js` — green (it asserts on builtin lists,
  keyword lists and doc pointers, so language additions need extension updates).
* For performance-sensitive changes: the A/B procedure in
  [optimization §9](../performance/optimization.md) and, where relevant, the bench
  runners ([benchmarking](benchmarking.md)).

### Making a release

1. Set the version in `src/main.cpp` (`kVersion`) and
   `editors/vscode/package.json`. Turn CHANGELOG.md's `[Unreleased]` into
   `## [<version>] — <date>` and add a new, empty `[Unreleased]` above it.
2. Make sure the four gates pass ([Continuous checks](#continuous-checks-to-run-before-a-change-lands)),
   commit, and push the branch and `main`. Wait for CI to pass.
3. Tag the commit and push the tag:

   <!-- no-run -->
   ```bash
   git tag -a v0.4.0 -m "cstar 0.4.0"
   git push origin v0.4.0
   ```

4. CI builds and tests the packages again from the tag. The `release` job then
   publishes them ([Continuous integration](#continuous-integration)).
5. Optional: submit the winget manifests (the release's
   `cstar-<version>-winget-manifests.zip`) to
   [microsoft/winget-pkgs](https://github.com/microsoft/winget-pkgs) as a pull
   request, following its contributing guide.

`python3 tools/release/release-notes.py <version>` shows the notes the release
will get.

### Continuous integration

GitHub Actions (`.github/workflows/ci.yml`) runs five jobs for every push to
`main` or a `phase-*` branch, for every pull request to `main` and for every
`v*` tag. `linux` and `dist` start at once; the other three wait for `dist` and
use what it uploads. A `v*` tag adds a sixth job, `release`
([Making a release](#making-a-release)).

**`linux`** (Ubuntu 24.04) runs the four gates:

1. a build that fails on any compiler warning;
2. `make test`;
3. `node editors/vscode/test/smoke.js`;
4. `python3 tests/check_docs.py` (code samples and links).

**`dist`** (Ubuntu 24.04) builds every package the way a release is built:

- on a `v*` tag, first checks that the tag is `v` + the version being built
  (`make print-version`, from `kVersion` in `src/main.cpp`), and fails at
  once otherwise;
- installs clang, make, the libcurl headers, `nsis`, PyYAML and `osslsigncode`;
- unpacks the two llvm-mingw releases into `~/toolchains`:
  - the Linux-hosted cross compiler, for `make windows`;
  - the Windows-hosted zip, for `make sdk`.

  The downloads are cached with `actions/cache`, keyed by the llvm-mingw
  version.
- builds the Linux driver in an `ubuntu:22.04` container (clang 14), so the
  packages need only glibc 2.34 (see [Building the packages](#building-the-packages));
- runs `make windows sdk build-win/pathedit.exe`, then signs in two rounds
  around `make dist LINUX_CSTAR=<that driver>` and finishes with `make sums`
  ([Code signing](code-signing.md#how-ci-signs)):
  - through SignPath Foundation when the repository has the
    `SIGNPATH_API_TOKEN` secret;
  - else with a throwaway test certificate (`tools/dist/windows/sign-test.sh`)
    on a branch, and not at all on a `v*` tag (the release is unsigned until
    SignPath is set up).
- builds the same packages under `UPGRADE_FROM` (`0.3.99-upgradetest`, in
  `dist-old/`, setup unsigned) for the upgrade checks;
- fails on any compiler warning in either build, on a missing or extra file in
  `dist/`, on a checksum that does not match, and on a `.deb` that does not
  depend on glibc 2.34;
- uploads two artifacts:
  - `cstar-windows-sdk`: `build-win/sdk/`, kept one day;
  - `cstar-<version>-packages`: the five files in `dist/`, kept seven days.
    It is the file set a release would attach;
  - `cstar-upgrade-from`: `dist-old/`, kept one day;
  - `cstar-<version>-winget`: the manifests `make winget` wrote and checked,
    kept seven days.

**`windows-test`** (Windows Server 2022):

- downloads the SDK;
- sets up Python 3.12 for the HTTP check;
- runs `bash tests/run_tests_windows.sh -j 4` natively in the runner's Git
  Bash, for at most 15 minutes: a suite that has not ended by then fails as
  `suite_time_limit`, and what it found so far is still published;
- runs the editor smoke test natively, and
  `tests/editor/test_run_command_windows.ps1`: the ▶ Run command, as the
  extension builds it, executed in PowerShell 7, Windows PowerShell 5.1, cmd
  and Git Bash on a folder named `it's a test & co`.

`CI=true` turns any skipped check into a failure, so every case and every
end-to-end check runs on real Windows.

**`linux-install`** runs [`tests/dist/test_linux_packages.sh`](#install-tests-for-the-packages)
on the packages in clean `ubuntu:22.04`, `debian:12` and `ubuntu:24.04`
containers. Each container installs the older `.deb`, then the new one over it
with apt, runs the whole suite through it, then purges it. It then installs
the `.tar.gz` over the older tarball's install, uses it and uninstalls it.

**`windows-install`** runs [`tests/dist/test_windows_setup.ps1`](#install-tests-for-the-packages)
on Windows Server 2022 and 2025. It upgrades from the older setup (another
folder, the same folder, while cstar runs), then installs the setup silently,
uses cstar from a new terminal, checks the signatures (`-ExpectSigner`, the
job output `signer`), reinstalls, uninstalls, and checks the zip against the
SDK. On Server 2025 it also runs `winget validate` on the
manifests (installing winget first if the image has none).

**`release`** runs only for a `v*` tag, and only after all five jobs above
have passed. It is the only job allowed to write to the repository
(`permissions: contents: write`). It:

- downloads the `cstar-<version>-packages` and `cstar-<version>-winget`
  artifacts, the files the other jobs tested;
- checks them against `SHA256SUMS`;
- zips the manifests as `cstar-<version>-winget-manifests.zip`;
- writes the notes from CHANGELOG.md's `## [<version>]` section
  (`tools/release/release-notes.py`, which fails if the section is missing or
  empty);
- creates the GitHub Release `cstar <version>` with `gh release create`,
  marked as a pre-release when the version has a `-`. If a release with that
  tag already exists, the job fails instead of replacing it.

The install jobs change the system they run on, so they run only on CI's
throwaway runners and containers. The suites and install tests print `FAIL`
blocks, which `.github/ci-annotate.sh` turns into annotations. Their summary
lines become notices, so a failure and the counts read on the run's page
without opening the logs.

`linux`, `dist` and `windows-test` run the same commands as above, so a change
that passes locally passes there too.
