# Command-line reference

```text
cstar <file.cst> [args...]              # shorthand for `run`
cstar run   [<file.cst> [args...]]      # compile (cached) and execute
cstar build [<file.cst>] [-o out]       # emit a native executable
cstar check [<file.cst>]                # parse + analyse only
cstar start [--name <name>] [<file.cst> [args...]]   # run in the background
cstar start | stop | restart | delete <name>
cstar enable | disable <name>
cstar list
cstar logs  <name> [-n <lines>] [-f]
cstar new <folder>                      # make a program
cstar new --package <name> [<folder>]   # make a package
cstar install                          # download the packages of cstar.toml
cstar add <git-url> | <name> [<version> | <commit>]   # add or update a package
cstar --help | -h
cstar --version | -v                    # prints: cstar 0.4.0
```

The normative statement of this contract is SPEC §10; this page adds the
observed behaviour. The command was called `pentest` before v0.3; that alias,
the `.pen`/`.pent` extensions and `$PENTEST_PATH` were removed in 0.4.

## Source files

* A source path **must end in `.cst`**. Anything else is a usage error
  (exit `2`) — in particular `.pentest` (the old compiled-binary extension)
  is rejected as input. A file with the removed `.pen` or `.pent` extension
  gets a second line saying what to rename it to:

  <!-- no-run -->
  ```text
  error: source path must end with '.cst': 'scan.pen'
  rename it to 'scan.cst' (the .pen/.pent extensions were removed in cstar 0.4)
  ```

  To rename every old file in a folder tree at once (bash):

  ```bash
  find . -name '*.pen' -o -name '*.pent' | while read -r f; do git mv "$f" "${f%.*}.cst"; done
  ```

  (use `mv` instead of `git mv` outside a git checkout).
* Without a path, `run`, `build` and `check` use **`./index.cst`**; if it
  does not exist that is a usage error (exit `2`).
* Source is UTF-8. An empty file is a valid, silent program. A UTF-8
  byte-order mark at the start of a file is ignored. A file saved as UTF-16
  or UTF-32 (as Windows PowerShell 5.1's `>` and `Out-File` do) is refused
  with `error: source file is UTF-16; save it as UTF-8` (SPEC §3.1).
* Imports are resolved relative to the importing file, then the current
  working directory, then the [packages](packages.md) of `cstar.toml`, then
  `$CSTAR_PATH` — see [modules](modules.md#resolution). Imported files are ordinary source files;
  the entry path rules do not restrict them.

## Commands

### `run`

Compiles the program (or reuses a cached executable) and executes it.
Standard input, output and error are inherited. **The program's own exit code
becomes `cstar`'s** — except that an uncaught cstar runtime error exits
`1` by definition.

Extra arguments after the file are passed to the program unchanged, including
ones that look like options (`cstar run scan.cst --help` gives the program
`--help`; `cstar` reads only the options before the file). The program reads
them with `args()`, which returns them as a list of text without the program
name; a program made by `build` gets its own arguments the same way. Programs
read environment variables with `env(name[, default])` (SPEC §5.11.10).

```bash
echo bob | build/cstar run greet.cst
```

### `build`

Writes a native executable and does **not** run it. The default output is the
source's **basename without its extension**, written to the **current working
directory** — not next to the source (`tools/scan.cst` → `./scan`); `-o out`
overrides it. If that default name is an existing directory (e.g. `lib.cst`
next to a `lib/` module folder), `build` stops with a usage error (exit `2`)
and asks for `-o`. `-o` may be given once and needs an argument. `build` never *serves* from the program cache, but it does use the
shared compiled-runtime object (below).

A program with imports contains the full path of each imported file, because an
uncaught error in that file is reported with it (`/home/me/scan/ports.cst:12: runtime
error: …`). Keep this in mind when you give the program to others: a path can include
your user name. The program's own file is named as you typed it.

The result depends only on the system C library, libm and libcurl.

### `check`

Runs the lexer, parser and semantic pass — **no code generation and no
`clang`**. Silent with exit `0` on success; on failure prints diagnostics and
exits `1`. This is what the VSCode extension calls for live error squiggles. It
takes no arguments beyond the file.

`check` is **strict about imports**: it loads the whole module graph and
validates every imported declaration, including ones `run`/`build` would prune
as unused. Diagnostics can therefore point into imported files. See
[modules](modules.md#selective-loading-you-only-pay-for-what-you-name).

Lexer and parser errors stop at the *first* error. The semantic pass reports
**every** error it finds before failing.

### `start`, `stop`, `restart`, `delete`, `list`, `logs`

Keep programs running in the background, start them again after a crash and
read their output: see [background programs](processes.md) (SPEC §10.1).

### `new`

Makes the first files of a program, or of a [package](packages.md) with a test, and
prints the command that tries them:

```console
$ cstar new hello
made hello/cstar.toml
made hello/index.cst
run it with: cstar run hello/index.cst
$ cstar run hello/index.cst
hello, world
```

The folder can be there already and hold other files, such as a cloned repository
(`.` is the current folder). `new` never overwrites a file: if one of its files is
there, it says so, makes nothing and exits with `1`. For packages, see
[publishing a package](publishing.md).

### `add`

`cstar add <git-url>` adds a [package](packages.md#packages-from-git) to
`cstar.toml` and installs it; `cstar add <name>` updates one that is there. Both
take the highest version, or the version or full commit id that follows. Without
a `cstar.toml` here or in a folder above, `add` makes one in the current folder.
After an error nothing has changed.

### `install`

Downloads the [packages from git](packages.md#packages-from-git) that the nearest
`cstar.toml` (in the current folder or above it) names, and writes `cstar.lock`. Only
`install` and `add` use the network and `git`. It prints a line for each
package that it installed, or `everything is installed`. The packages are kept in
`packages/` in the cache directory; you can delete that folder and install again.

## Exit codes

| Code | Meaning |
|---|---|
| `0` | success (including an empty program) |
| `1` | lexer/parser error, semantic error, uncaught runtime exception, unreadable source file, missing `clang`, or a failed `clang` run; for the background commands also an unknown app name, or an app that is already running; for `new` a file that is there already |
| `2` | usage error: no input file (and no `./index.cst`), a path not ending in `.cst`, a default `build` output that is an existing directory, an unknown option, `-o` without a path, extra arguments to `check`, an invalid app or package name |

Usage errors print `error: <reason>` followed by the usage text on stderr.

## The `run` cache

* Location: `$XDG_CACHE_HOME/cstar/`, falling back to `~/.cache/cstar/`.
* Contents: `<key>.bin` (a compiled program) and `rt-<key>.o` (the runtime
  compiled once and linked into every program). Compiling the runtime is by
  far the slowest part of a cold build, so `make` precompiles it and embeds
  the object in the driver: a cold cache installs that object directly (no
  clang run), and `rt-<key>.o` is the fallback for a different CPU or an older
  build. The object key covers the runtime content, the compile flags and the
  current CPU's fingerprint (its cpuid feature flags), so a cache shared across
  machines never serves another ISA's machine code.
* Program key: `sha256(source bytes [+ dependency paths and contents]
  + version string + toolchain identity)`,
  where *toolchain identity* is the size and mtime of the running `cstar`
  binary. Editing a program re-keys it; rebuilding or upgrading `cstar`
  re-keys **everything**, so a stale executable can never be served.
* When the program imports modules, the key material also includes the
  canonical path and full contents of every dependency (in load order), so
  editing any imported file re-keys the program too. The module files
  themselves are never needed again after compilation.
* The hash is a SHA-256 built into `cstar`, so no external tool is needed.
  Only when the cache directory cannot be found or created does the driver
  disable caching, and then every `run` compiles. The program is then
  built in the scratch directory, which the driver removes (binary
  included) just before the program starts — it runs from an open file
  descriptor — so a cache-less run leaves nothing in `$TMPDIR`.
* It is always safe to delete the directory.

## The compile pipeline, as the driver runs it

1. read the source → lex → parse (all in-process);
2. **link imports**: resolve, parse and flatten the module graph, rename
   imported declarations, prune unreachable imported code in `run`/`build`
   mode (`src/modules.cpp`; skipped entirely when the program has no imports);
3. semantic analysis (all in-process);
4. generate `gen.c` and write it, with the embedded `cstar_rt.c` /
   `cstar_rt.h`, into `$TMPDIR/cstar-XXXXXX/` (`/tmp` by default);
5. obtain the runtime object: install the precompiled object embedded by
   `make` when the host CPU fingerprint matches, otherwise compile it to
   `rt-<key>.o` (`clang <flags> -c …`);
6. link: `clang <flags> -o <out> gen.c <runtime.o> -lm -lcurl`
   (or `gen.c cstar_rt.c` when neither object is available). `<flags>` are
   `-std=c11 -O3 -march=native -Wno-unknown-warning-option
   -Wno-invalid-feature-combination`; the last two keep clang 18's warning
   about AVX10 CPUs (Intel Xeon 6) out of every compile (SPEC §10);
7. for `run`: store under the program key and `exec` it — or, with no
   usable cache, unlink the binary and the scratch directory and `exec` it
   from the still-open file descriptor (`fexecve`), so nothing is left
   behind.

**Which `clang`:** when the driver sits in an SDK folder, it uses that SDK's own
compiler and ignores `PATH`. An SDK folder is `bin/cstar` (`bin\cstar.exe` on
Windows) next to `toolchain/bin/clang`. Otherwise it uses `clang` from `PATH`.
If neither exists, the driver prints `error: 'clang' was not found on PATH; the
cstar toolchain requires clang to build programs` and exits `1`.

## Environment variables

| Variable | Effect |
|---|---|
| `XDG_CACHE_HOME` | base of the cache directory (default `~/.cache`) |
| `XDG_STATE_HOME` | base of the data of [background programs](processes.md) (default `~/.local/state`) |
| `TMPDIR` | base of the per-build scratch directory (default `/tmp`) |
| `CSTAR_PATH` | colon-separated (`;` on Windows) extra roots searched for imported modules, after the importing file's directory and the working directory |
| `CSTAR_PROJECT` | the folder where the search for [`cstar.toml`](packages.md) starts, instead of the folder of the program; editors use it to check a copy of a file |
| `PATH` | must contain `clang`, unless the driver is in an SDK folder with its own compiler (a cached `run` calls no compiler) |

Besides `cstar.toml`, no other environment variable or configuration file is
read by the driver on Linux. Programs read their own variables with `env()`; the
runtime itself reads `CSTAR_UNBUFFERED`: with the value `1`, a program writes
its output after every `print` even to a file or pipe (SPEC §10.1). On
Windows, `LOCALAPPDATA`, `TMP`/`TEMP` and `USERPROFILE` replace `HOME` and
`TMPDIR` (below).

## On Windows

`cstar.exe` runs natively on Windows since `0.4.0`: install it with
the setup program or the zip ([INSTALL.md](../../INSTALL.md)),
or [build it](../development/building-and-testing.md#building-cstarexe-for-windows).
Every command works as on Linux, and every test program gives the same output.
The Windows SDK folder carries its own compiler: llvm-mingw's clang in
`toolchain\`. `run` and `build` from `bin\cstar.exe` therefore need nothing on
`PATH`. A `cstar.exe` outside an SDK folder needs an llvm-mingw `clang` on
`PATH`. The differences (SPEC §10):

- Paths may use `\` or `/`, and drive letters: `cstar check C:\work\app.cst`.
  An absolute path inside a message is printed in Windows form.
- `build tools\scan.cst` writes `scan.exe` in the current folder.
- The run cache is `%LOCALAPPDATA%\cstar\` (entries `<key>.exe`), or
  `%XDG_CACHE_HOME%\cstar\` when `XDG_CACHE_HOME` is set.
- [Background programs](processes.md) keep their data in
  `%LOCALAPPDATA%\cstar-state\`, and `stop` ends a program at once.
- Scratch folders (`cstar-XXXXXX`) go under `%TEMP%` (Windows' order: `%TMP%`,
  `%TEMP%`, `%USERPROFILE%`) and are removed as on Linux; `TMPDIR` is not used.
- `CSTAR_PATH` entries are separated by `;`, as in
  `%PATH%`, because `:` belongs to drive letters.
- The SDK's `toolchain\bin\clang.exe` is used when it is there. Otherwise
  `clang` is looked up as `clang.exe` in the `PATH` entries only, never in the
  current folder. The compiler gets an empty stdin: the program owns the
  input.
- A program runs as a child of `cstar.exe`, which waits and exits with the
  program's exit code. Ctrl+C goes to the program. A cache-less run's
  executable and scratch folder are deleted when it exits.
- Output is written byte for byte: `\n`, never `\r\n`, in UTF-8. Every message
  is identical to Linux. A compiled program behaves the same way:
  - its standard streams are binary;
  - a console shows its UTF-8 output, because the code page is switched to
    UTF-8 while it runs and restored afterwards;
  - `open()` takes UTF-8 paths;
  - it has an 8 MiB stack, like Linux's default.
- `input()` strips a `\r\n` line ending as well as `\n`, on every OS, so a
  console line reads the same as a Linux one.
- `http_get`/`http_post` use WinHTTP, which is part of Windows, so nothing
  extra is installed. Requests and responses are the same as with Linux's
  libcurl. Windows' own certificate store and proxy settings apply
  (`http_proxy` variables are not read). The 30-second limit applies to each
  step, and a failed connection's error text is WinHTTP's (status `0`).
