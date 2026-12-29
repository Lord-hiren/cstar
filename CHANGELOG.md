# Changelog

All notable changes to cstar (called Pentest before v0.3). Dates and commit ids
are from the repository history. The format follows
[Keep a Changelog](https://keepachangelog.com/); versions are the strings
reported by `cstar --version` (`pentest --version` before v0.3). Entries below
the Unreleased section use the names of their time. For the narrative see
[docs/history](docs/history/README.md).

## [Unreleased]

## [0.7.0] — 2026-12-29

The first release since 0.3.0. It includes everything in
[0.4.0](#040--2026-12-19) and [0.4.0-preview.1](#040-preview1--2026-11-26)
below (neither was published), plus the changes in this section. Highlights
since 0.3.0:

- **Windows x64, natively:** `cstar.exe` with its own bundled C compiler
  (llvm-mingw's clang), a per-user setup program (no administrator rights;
  adds cstar to PATH and removes it again cleanly) and a portable zip.
  Programs behave byte for byte as on Linux; HTTP uses WinHTTP, so nothing
  extra is installed.
- **Linux packages:** a `.deb` for Ubuntu 22.04+ and Debian 12+, and a
  `.tar.gz` with an install script for any x86-64 Linux with glibc 2.34+.
- **Installing and upgrading:** [INSTALL.md](INSTALL.md); upgrades over an
  older version are tested on both systems; winget manifests (`cstar.cstar`).
- **Language:** `args()` and `env()`; UTF-8 sources with a byte-order mark
  are accepted, and UTF-16/UTF-32 sources get a clear error.
- **Native interop (SPEC §15):** `cfunc` functions with C bodies, `extern`
  blocks that call shared libraries, the `ptr` and `buffer` types, and
  reading and writing other processes' memory with `proc_open`.
- **Servers (SPEC §5.11.11–§5.11.14):** JSON written and read as Python's
  `json` module does, TCP sockets, an event loop with callbacks in the style
  of Node.js, and an HTTP server with routes and static files (`http_app`).
- **Faster:** programs that make many small values, objects, method calls
  and arithmetic on objects; the HTTP server answers 1.44–1.98× as many
  requests as Node.js's `http` module
  ([measurements](docs/performance/vs-node.md)).
- **Background programs (SPEC §10.1):** `cstar start`, `stop`, `restart`,
  `list` and `logs` keep programs running without a terminal and start them
  again after a crash; `cstar enable` starts them with the computer.
- **Packages (SPEC §16):** `cstar.toml` and `cstar.lock`, `cstar install` and
  `cstar add` from git, `cstar new` for programs and packages, and
  [publishing a package](docs/guide/publishing.md) with git tags.
- **Errors in imported files** name that file, with its own line.
- **Editor:** the VS Code extension finds the installed cstar by itself on
  Windows, and its ▶ Run button works in PowerShell, Command Prompt and Git
  Bash.
- **Removed:** the legacy Pentest names (`pentest`, `.pen`/`.pent`,
  `$PENTEST_PATH`, the editor's `pentest.*` settings).
- **Built and tested by CI:** every push runs the suite on Linux and Windows
  and install-tests the packages on clean systems; a release tag publishes
  exactly those files. The Windows files are not signed yet (SmartScreen
  warns; [INSTALL.md](INSTALL.md) says what to do).

### Added

- **JSON** (SPEC §5.11.11): `json_text(value[, indent])` turns `None`, bools,
  numbers, text, lists, tuples and maps into JSON text, byte for byte as
  Python's `json.dumps` writes it (`indent` as a number of spaces or a text),
  with Python's errors for values that have no JSON form.
  `json_parse(source)` reads JSON text or UTF-8 bytes back into maps, lists,
  text, ints, floats, bools and `None` as Python's `json.loads` does, and
  rejects bad input with Python's messages and positions
  (`Expecting ',' delimiter: line 3 column 7 (char 25)`). Both names are
  shadowable: a program's own
  `json_text` or `json_parse` keeps working.
- **TCP sockets** (SPEC §5.11.12): `tcp_connect(host, port[, timeout])`
  returns a `socket` with `send`, `recv`, `shutdown`, `set_timeout` and
  `close`; `tcp_listen(host, port[, backlog])` returns a `listener` whose
  `accept()` gives a socket for each incoming connection (port `0` picks a
  free port, read back from `l.port`). IPv4 and IPv6, host names resolved
  by the OS, blocking calls with optional timeouts, and every failure an
  `OSError` with the same text on Linux and Windows (`cannot connect to
  127.0.0.1:9: connection refused`). Both names are shadowable.
- **Event loop** (SPEC §5.11.13): one program serves many sockets without
  blocking, with callbacks in the style of Node.js. `l.on_accept(fn)`,
  `s.on_data(fn)` and `s.on_error(fn)` watch listeners and sockets;
  `s.write(data)` never waits (what the OS does not take at once is queued,
  `s.pending` counts it) and `s.end()` closes once the queue is sent.
  `after(seconds, fn)` and `every(seconds, fn)` return a `timer` with
  `cancel()`; `run_loop()` calls the callbacks until nothing is left to wait
  for, or until `stop_loop()`. Linux waits with `epoll`, Windows with
  `WSAPoll`. All four names are shadowable. If the operating system's wait
  itself fails, `run_loop()` raises `OSError: run_loop() failed: <reason>`
  rather than spinning.
- **HTTP server** (SPEC §5.11.14): `app = http_app()`, then
  `app.route("GET", "/users/<id>", fn)` and `app.listen(host, port)`, and
  `run_loop()` serves HTTP/1.1 on the event loop. A handler gets a `request`
  (`method`, `path`, `params`, `query`, `headers`, `body`, `text()`,
  `json()`) and returns its response: text is HTML, bytes are binary, a map
  or list is JSON, `None` is 204, and `(body, status[, headers])` sets the
  rest. Unknown paths get 404, a wrong method 405 with `Allow`, a handler
  error 500 (printed on stderr; the server keeps running). Keep-alive,
  pipelining and HEAD work without any code. The name is shadowable.
  `app.static("/assets", "public")` serves a folder's files: `Content-Type`
  by extension, `index.html` for a folder, `Last-Modified` with 304 for
  `If-Modified-Since`, and nothing outside the folder (`..`, dot files and
  links out of it are 404).
- **Background programs** (SPEC §10.1): `cstar start api.cst 8080` compiles a
  program and keeps it running without a terminal, and starts it again after a
  crash (with growing delays; after 8 quick crashes in a row it gives up).
  `stop`, `restart`, `delete`, `list` and `logs [-n <lines>] [-f]` do the
  rest. `restart` compiles first, so a version that does not compile never
  replaces a running one. Each app has its own supervising process and a log
  that is rotated at 10 MiB, on Linux and Windows
  ([guide](docs/guide/processes.md)).
- **Apps that start with the computer** (SPEC §10.1): `cstar enable <name>` makes
  an app start whenever the computer does, `cstar disable <name>` ends that, and
  `cstar list` shows it under `BOOT`. The program of the last `start` or
  `restart` runs, so nothing is compiled then. On Linux one systemd user service
  starts all enabled apps, also with nobody logged in; on Windows they start
  when the user logs on.
- **Packages in local folders** (SPEC §16): a file `cstar.toml` names the
  packages that a program uses (`ports = { path = "../ports" }`), and
  `import ports` finds them from any folder. A package sees only its own files
  and what its own `cstar.toml` names. See [packages](docs/guide/packages.md).
- **`cstar add <git-url>`** (SPEC §16.10) finds the newest version of a package,
  writes it into `cstar.toml` and installs it. `cstar add <name>` updates a
  package, and a version or commit can follow. The rest of `cstar.toml` stays
  as it is.
- **`cstar install`** (SPEC §16.9) downloads the packages from git that
  `cstar.toml` names (`{ git = "<url>", version = "1.2.0" }`), takes the lowest
  versions that satisfy every package, and records commits and checksums in
  `cstar.lock`. Nothing in a package is run, and cstar does not compile a
  package whose files were changed.
- **`cstar new hello`** (SPEC §16.11) makes a program that is ready to run, and
  `cstar new --package ports` a package with a test. No file is ever overwritten.
  [Publishing a package](docs/guide/publishing.md) leads from there to a version
  that others get with `cstar add`.
- **`CSTAR_UNBUFFERED=1`** in a program's environment makes each `print`
  appear at once in a file or pipe, as on a terminal.
- **Benchmarks against Node.js.** `bash bench/run-server.sh` serves the same
  three routes (`GET /plain`, `GET /json`, `POST /echo/<id>`) from cstar's
  `http_app` and from Node.js's `http` module, checks every reply byte for
  byte, and times both with a new keep-alive load generator,
  `bench/tools/httpload.c` (epoll on Linux, `WSAPoll` on Windows).
  `tools/hpcbench` gains `js` variants run with `node` (ptrlist), a text and
  map workload (`wordfreq`), and whole-process wall time and peak RSS
  columns. The numbers measured for Phase 19 are in
  [docs/performance/vs-node.md](docs/performance/vs-node.md).

### Changed

- **Programs that make many small values run faster.** Memory blocks of at
  most 512 bytes come from 64 KiB pages instead of one `malloc` each. The
  word-count benchmark's timed section takes 0.63 s instead of 2.99 s (4.7×),
  joining many texts is 2.1× faster, and the HTTP server answers 7–19% more
  requests per second. Peak memory fell from 83 to 65 MB in the word count.
  Output and the moments the collector runs are the same
  ([measurements](docs/performance/vs-node.md)).
- **Objects are smaller and their attributes faster.** An instance keeps only
  its attribute values; the names are shared by all instances that got the
  same attributes in the same order. An instance with two attributes takes 128
  bytes instead of 288, and each `obj.name` in a program remembers where it
  last found the attribute. A benchmark over objects with five attributes takes
  0.36 s instead of 1.45 s (4.0×) and 59 MB instead of 226 MB; walking a linked
  list of a million objects is 1.23× faster, in 196 MB instead of 352 MB.
  Output is the same. Automatic collections happen at other moments, because
  the collector counts bytes and objects have fewer of them
  ([measurements](docs/performance/vs-node.md#after-19-03-2026-12-23-smaller-instances)).
- **Method calls and arithmetic on objects are faster.** Each `obj.method(…)`
  in a program remembers the method it called last. A `for` loop in a function
  whose body only does arithmetic on object attributes, small methods
  included, checks its objects once per pass and then runs as plain machine
  arithmetic. The benchmark over objects with five attributes takes 0.081 s
  instead of 0.379 s (4.7×) and is now 1.29× as fast as Node.js; one that
  moves 200 000 particles takes 0.122 s instead of 0.709 s (5.8×). Output is
  the same
  ([measurements](docs/performance/vs-node.md#after-19-04-2026-12-24-arithmetic-on-objects)).

### Fixed

- **`cstar install` on Windows leaves no git running.** When git printed more
  than cstar reads (the file list of a package far over the size limit),
  cstar ended only Git's `cmd\git.exe`, the git found on a usual PATH, which
  starts the real git and waits for it. That one kept running for hours after
  `package '<name>' is too large`, using a processor core and holding the
  console's output open, so a script waiting for `cstar install` waited with
  it. Each git command now runs in a job of its own, and everything it
  started ends with it.
- **Several `cstar run` commands at the same moment** on a program that is not in
  the run cache yet all run it. On Linux one of them could stop with
  `error: cannot execute '….bin': Text file busy` (known issue 15).
- **`repr()` and `ascii()` of an `fvec` or `ivec`** gave empty text; they now give
  its display form, `[1.5, 2.0]` (known issue 11).
- **The generated C has no unused variables:** clang `-Wall` reported number
  variables that a program sets and never reads, and flags that no code used
  (known issue 12). Nothing changes for programs.
- **No name of a program can clash with a name in the generated C.** Some valid
  programs stopped with a clang error: a global named `roots`, a function named
  `abi`, a captured variable named `alloc` or `pinned`, number variables `n` and
  `ok_n` together, functions `fib` and `fib_i` together. Worse, `variable.a b_c`
  and `variable.a_b c` silently shared one value. Every kind of generated name
  now has a prefix of its own (known issue 14).
- **An uncaught error in an imported file names that file.** It was reported
  with the line of the imported file or package but the name of the program's
  own file (`index.cst:5` for line 5 of `m.cst`), and so were errors in the
  handlers of an HTTP server. The message now has the imported file's full
  path, as compile errors do, so a program made by `cstar build` contains the
  full paths of the files it imports (SPEC §9.3; known issue 13).
- **Captured variables survive a collection at a function's entry.** When a
  function whose variables are captured by a nested function was called just
  as the collector was due, the storage of those variables was freed while
  the function still used it. The closure it returned could then read another
  closure's values (or the program could crash). The collector now keeps that
  storage for as long as the function runs (`gc_closure_cells`).
- **`max` and `min` of a range no longer crash.** `max(range(5, 10))` read
  the range's start as an address and stopped with a segmentation fault; a
  text argument read a few bytes past its end (`bi_minmax_range`).
- **A nested function used as a value is the nested one.** Inside a
  function that declares `inner():`, reading `inner` (`f = inner`,
  `pass_on(inner)`) took a top-level function of the same name if there
  was one, although calling `inner()` already reached the nested one; in an
  imported module the same happened with a function of the entry file.
  SPEC §7.2 makes the nested name a local, so it now wins in both.
- **No warning about the CPU on Intel Xeon 6 machines.** With clang 18,
  `-march=native` on a CPU that reports AVX10 next to AVX-512 printed
  `warning: invalid feature combination: … will be promoted to avx10.1-512`
  on every compile (each uncached `run` and every `build`), and `make` failed
  its warning-free check there (the likely cause of the v0.4.0 tag's failed CI
  build). The driver and `make` now pass `-Wno-unknown-warning-option
  -Wno-invalid-feature-combination` (SPEC §10), which older clangs accept
  silently. An unknown warning name in a C body's `#pragma clang diagnostic`
  is no longer reported either.

## [0.4.0] — 2026-12-19

cstar runs natively on Windows as well as Linux, and installs from ready-made
packages. 0.4.0 was tagged (`v0.4.0`) but never published; it ships, with
everything after it, in 0.7.0 (above). It includes everything in
[0.4.0-preview.1](#040-preview1--2026-11-26) below (never published on its
own), plus the changes in this section. Highlights since 0.3.0:

- **Windows x64, natively:** `cstar.exe` with its own bundled C compiler
  (llvm-mingw's clang), a per-user setup program (no administrator rights;
  adds cstar to PATH and removes it again cleanly) and a portable zip. Programs
  behave byte for byte as on Linux; HTTP uses WinHTTP, so nothing extra is
  installed.
- **Linux packages:** a `.deb` for Ubuntu 22.04+ and Debian 12+, and a
  `.tar.gz` with an install script for any x86-64 Linux with glibc 2.34+.
- **Installing and upgrading:** [INSTALL.md](INSTALL.md); upgrades over an
  older version are tested on both systems; winget manifests (`cstar.cstar`).
- **Language:** `args()` and `env()`; UTF-8 sources with a byte-order mark
  are accepted, and UTF-16/UTF-32 sources get a clear error.
- **Editor:** the VS Code extension finds the installed cstar by itself on
  Windows, and its ▶ Run button works in PowerShell, Command Prompt and Git
  Bash.
- **Native interop (SPEC §15):** `cfunc` functions with C bodies, `extern`
  blocks that call shared libraries, the `ptr` and `buffer` types, and
  reading and writing other processes' memory with `proc_open`, on Linux and
  Windows.
- **Removed:** the legacy Pentest names (`pentest`, `.pen`/`.pent`,
  `$PENTEST_PATH`, the editor's `pentest.*` settings).
- **Built and tested by CI:** every push runs the suite on Linux and Windows
  and install-tests the packages on clean systems; a release tag publishes
  exactly those files. The Windows files of 0.4.0 are not signed yet
  (SmartScreen warns); signing through SignPath Foundation is prepared.

### Added
- **C functions** (SPEC §15.3): `cfunc
  name(param: ctype, …) -> ctype:` with a body written in C, and
  `cinclude "<header>"`. A C function is an ordinary function value; its
  arguments are checked and converted at the call (exact `TypeError`/
  `ValueError` messages at the call line, SPEC §15.8) and its result is
  converted back. The C types are the numbers (`int`/`i64`, `i32`, `i16`,
  `i8`, `u64`/`usize`, `u32`, `u16`, `u8`, `float`/`f64`, `f32`), `bool`,
  `None`, `text` (a NUL-terminated copy for the call; also a result, copied
  back and checked as UTF-8) and `bytes` (a pointer plus `<name>_len`, not
  copied). A body raises a cstar exception with `cstar_raise(class,
  message)` at the line of the call, and the call's own text copies are
  reclaimed when it does. `cinclude "file.h"` adds a local header, found
  from the naming `.cst` file's folder (`cannot find header '<file>'`); its
  contents, and the local headers it includes, are part of the run-cache
  key. clang's errors and warnings in a C body name the `.cst` line, and an
  unbalanced body is the compile error `cfunc '<f>' has unbalanced braces in
  its C body`. `cfunc`, `cinclude` and `extern` stay ordinary names outside
  their declaration shapes. The editor highlights C bodies as C and
  documents both words.
- **extern blocks** (SPEC §15.4; Linux and Windows): `extern "lib", …:`
  with indented typed declarations, `NAME(param: ctype, …) [-> ctype] [as
  ALIAS]`, calls functions in shared libraries through typed C function
  pointers, with no foreign-function library. `"c"` and `"m"` name the C and
  math libraries; a `.so`/`.dll` suffix limits a string to its OS; a relative
  path is resolved from the declaring `.cst` file's folder. A library loads at
  the first call of a function from its block, after the arguments are
  checked; a failed load or lookup raises `OSError` (`cannot load library
  '<lib>' (tried …)`, `function '<name>' not found in library '<lib>'`) and is
  retried at the next call. On Windows a library is searched for in the
  program's folder and System32 only (never the current folder or `PATH`),
  and a resolved path is written with `\` only.
- **The `ptr` type** (SPEC §15.2): an opaque C pointer for `cfunc` and
  `extern` parameters and results. It displays as `<ptr 0x…>`, compares and
  hashes by address, is always truthy, and `p.address` reads the address as a
  signed `int` (`(void*)-1` is `-1`). `NULL` converts to and from `None`.
- **The `buffer` type** (SPEC §15.5): `buffer(n)` makes `n` zero bytes of
  fixed-length mutable memory and `buffer_from(x)` copies a `bytes` or buffer;
  both are shadowable like `args`/`env`. A buffer
  indexes, slices (to a new `bytes`), iterates and searches like `bytes`;
  `b[i] = v` writes a byte. `read(offset, n)`/`write(offset, data)` move bytes,
  and `read_T`/`write_T` read and write `u8 i8 u16 i16 u32 i32 u64 i64 f32 f64`
  at any offset, little-endian, with `_be` versions for big-endian (results
  identical to Python's `struct`). Every access must lie inside the buffer and
  every value fit its type, with exact `IndexError`/`ValueError`/`TypeError`
  messages (SPEC §15.8). As a `cfunc` parameter a buffer is `uint8_t* <p>`
  plus `<p>_len`, and as an `extern` one a `void*`: no copy, C writes it in
  place. `b.ptr()` is its address as a `ptr`. The storage never moves and is
  freed when the buffer is unreachable; a `ptr` does not keep it alive.
  The editor documents both builtins and every method.
- **Other processes' memory** (SPEC §15.6; Linux and Windows): `proc_open(pid)`
  returns a `process` with `read(address, n)` (a new `bytes`),
  `write(address, data)` (a `bytes` or buffer), `close()`, `pid` and `closed`.
  Every read or write is all-or-nothing: a write that stops part-way is
  undone. The OS decides who may open whom (Linux: the ptrace access check
  and Yama's `ptrace_scope`, through `/proc/<pid>/mem` and
  `process_vm_readv`/`process_vm_writev`; Windows: `OpenProcess` and
  `ReadProcessMemory`/`WriteProcessMemory`); refusals and failures are exact
  `OSError`s (`permission denied for process <pid>`, `no process with id <pid>`,
  `cannot read <n> bytes at 0x<addr> in process <pid>`). The collector closes
  the handle of an unreachable process. `proc_open` is shadowable (cstar now has
  83 builtins). The test suite reads and writes a second process, and checks a
  refused permission and a process that has exited, on Linux and Windows. This
  completes SPEC §15.
- **`args()` and `env(name[, default])`: programs can read their command-line
  arguments and environment variables** (SPEC §5.11.10).
  - `args()` returns a new list of text: the arguments after the program.
    `cstar run scan.cst host 80` and a built `./scan host 80` both give
    `["host", "80"]`. The program name is not included.
  - `env(name)` returns a variable's value as text, or `None` (or the given
    default) when it is not set.
  - On Windows both are read as UTF-8 from the wide command line and
    environment, so the program sees the same bytes as on Linux.
- **Shadowable builtin names** (SPEC §3.5). `args` and `env` are builtins but
  not reserved: a parameter, variable, function or import of that name wins,
  so programs with `*args` parameters or an `env` variable compile and run
  unchanged. The builtin is used only by a call where no such name exists. An
  imported module's own `args()`/`env()` calls always mean the builtins, even
  if the entry file declares an `env`. cstar now has 80 builtins, 78 of them
  reserved. Ten new cases and the `argenv` check (the suite is now
  403 = 387 cases + 16 checks).
- **winget manifests for the Windows setup.** `make winget` writes them
  (`cstar.cstar`, format 1.9.0, a per-user `nullsoft` install), ready for the
  release to publish and submit, and checks them against the setup. CI also
  runs `winget validate` on them.
- **Code signing through SignPath Foundation** ([policy](README.md#code-signing-policy),
  [details](docs/development/code-signing.md)). CI signs `cstar.exe` and
  `pathedit.exe` before packing them, then the setup. `SHA256SUMS` and the
  winget hash are made after signing. Until the SignPath project is set up,
  CI signs with a throwaway test certificate, and the install test checks the
  signatures on Windows.
- **Releases are published by CI.** Pushing a `v*` tag builds and tests the
  packages again, and only when every job has passed does the new `release`
  job create the GitHub Release: the five files, `SHA256SUMS`, the winget
  manifests and notes from this file (`tools/release/release-notes.py`). The
  tag must match `cstar --version`. A tag built without the SignPath secret is
  published unsigned rather than test-signed (the install test checks it).
- **Upgrades are tested.** CI builds the packages a second time under an older
  version and installs the real ones over them:
  - the Windows setup into another folder, into the same folder (stray files
    must disappear), and while cstar runs;
  - the `.deb` with apt, and the `.tar.gz` with `install.sh`.

### Changed
- **The Windows setup no longer upgrades over a running cstar.** If
  `cstar.exe` or its compiler is running from the install folder, the setup
  changes nothing: it offers Retry/Cancel, or exits with code 3 when silent.
  Before, the old version's files could stay behind next to the new ones.
- **`Installing guide.md` is now [INSTALL.md](INSTALL.md)**, rewritten for
  the release: where the files come from and how to check them against
  `SHA256SUMS`, the setup, winget (`cstar.cstar`), the zip, the `.deb` and the
  `.tar.gz`, upgrading and uninstalling.

### Fixed
- **The run cache served a program compiled under another path.** Running the
  same text as `t.cst` and then as `a/t.cst` reused the first compile, so
  runtime errors named `t.cst`. The cache key now covers the entry path as
  given, and the resolved relative `extern` library paths (SPEC §14.7). Every
  cached program is rebuilt once.
- **`-Wunused-parameter` on generated C for a `cfunc` that ignores a hidden
  length.** A body that never read a `bytes` parameter's `<name>_len` drew the
  warning on `gen.c` under `-Wextra`; the generator now marks every hidden
  length as used.
- **Compiler diagnostics on Windows ended their lines with `\r\n`.** A
  `cfunc`'s C errors and warnings came from clang straight onto the inherited
  stderr. `cstar.exe` now relays the compiler's stderr and writes `\n`, so
  the messages match Linux byte for byte (SPEC §10).
- **The editor missed a setup install in a folder with non-ASCII letters.**
  The VS Code extension read `HKCU\Software\cstar` with `reg query`, whose
  output is in the console's OEM code page, so `C:\Users\José\…` came back
  with replacement characters. It now reads a `reg export` file (UTF-16).
- **The VS Code extension works on Windows without settings.**
  - ▶ Run failed in a PowerShell terminal, the Windows default: it typed
    `"cstar" run "…"`, which PowerShell rejects, and doubled every backslash.
    Run now writes the command for the terminal's shell: `& '…' run '…'` in
    PowerShell, `"…" run "…"` in Command Prompt, POSIX quoting in bash, zsh and
    Git Bash (the Linux command is unchanged).
  - The extension finds a cstar installed by the setup in the folder the setup
    recorded (or `%LOCALAPPDATA%\Programs\cstar`), even in a VS Code started
    before the install. A `cstar.executable` such as `C:\tools\cstar.exe` is
    used as a path.
  - Imports in diagnostics and hover joined `CSTAR_PATH` with `:`; it is `;` on
    Windows (SPEC §14.2).

  CI runs the Run command in PowerShell 7, Windows PowerShell 5.1, cmd and Git
  Bash, and checks the lookup after a real setup install.
- **Source files written by Windows tools now work, or say what is wrong**
  (SPEC §3.1). This applies to the entry file, imported modules and `check`:
  - A UTF-8 byte-order mark at the start of a file is ignored. Line and column
    numbers count from the character after it.
  - A file saved as UTF-16 or UTF-32 is refused with one clear line,
    `<file>: error: source file is UTF-16; save it as UTF-8` (or `UTF-32`).

  Before, both failed with `unexpected character` at 1:1 and a garbled source
  line. Windows PowerShell 5.1's `>` and `Out-File` write UTF-16, and
  `Out-File -Encoding utf8` adds the mark. Eight new cases (the suite is now
  392 = 377 cases + 15 checks).

### Removed
- **The legacy Pentest names, kept "until v0.4"** (SPEC §2, §10, §14.2).
  cstar has one name now:
  - **the `pentest` command** (`build/pentest`): call `cstar` instead. `make`
    builds only `build/cstar`.
  - **`.pen` and `.pent` source files**: rename them to `.cst`. Such a path is
    a usage error (exit 2) whose second line names the new file:
    `rename it to 'scan.cst' (the .pen/.pent extensions were removed in cstar 0.4)`.
    To rename a whole tree in bash:
    `find . -name '*.pen' -o -name '*.pent' | while read -r f; do git mv "$f" "${f%.*}.cst"; done`.
  - **`.pen`/`.pent` modules** (and `__init__.pen`/`__init__.pent`): an import
    now finds only `<path>.cst` and `<path>/__init__.cst`; rename the files.
  - **`$PENTEST_PATH`**: put those folders in `$CSTAR_PATH`.
  - **the editor's `pentest.*` names**: the `pentest.executable`,
    `pentest.diagnostics` and `pentest.diagnosticsDelay` settings, the
    `pentest.run` and `pentest.toggleLineComment` command ids, the `.pen`/`.pent`
    file association and the fallback to a `pentest` CLI. Use the `cstar.*`
    settings and commands.

  The harness checks `legacy_extensions`, `cli_alias` and `module_path` now
  prove the removal (`legacy_extensions_rejected`, `no_legacy_alias`,
  `module_path`), and the editor smoke test checks the names are gone. The
  benchmark tooling (`bench/`, `tools/hpcbench/`) moved to `.cst` files and
  `build/cstar`; `bench/run.sh` gives the frozen M1 compiler `.pen` copies.

## [0.4.0-preview.1] — 2026-11-26

The first preview of 0.4: cstar runs natively on Windows, with its own C
compiler, and comes as files you can install on Windows and Linux. Highlights:

- **Windows:** a setup program (per user, no administrator rights) and a zip.
  Every test program behaves on Windows exactly as on Linux.
- **Linux:** a `.deb` package and a `.tar.gz` with an install script.
- **Not yet:** signed installers, winget and the removal of the legacy
  `pentest` names come with 0.4.0. See the
  [Installing guide](INSTALL.md) for what works in the preview.

### Added
- **Packages you can install** (`make dist`). The setup program, the zip,
  the `.deb`, the `.tar.gz` and a `SHA256SUMS` file:
  - **Windows setup** (NSIS, `tools/dist/windows/cstar.nsi`):
    - installs for the current user into `%LOCALAPPDATA%\Programs\cstar`;
    - adds `bin` to the user PATH through a small helper,
      `tools/dist/windows/pathedit.c`, which keeps the rest of PATH and its
      type byte for byte;
    - its uninstaller, under Settings → Apps, removes exactly what was installed.
  - **Windows zip:** the SDK folder, run in place.
  - **Linux `.deb`:** depends on `clang` and the libcurl headers. The Linux
    driver is built on Ubuntu 22.04 (`tools/dist/linux/build-portable.sh`), so
    the packages run on glibc 2.34 or newer.
  - **Linux `.tar.gz`:** installs with `install.sh`, into `~/.local` by
    default.

  Each was tested by installing it, running programs and uninstalling it. See
  [building the packages](docs/development/building-and-testing.md#building-the-packages)
  and the [Installing guide](INSTALL.md).
- **A self-contained Windows SDK folder with its own compiler.** `make sdk`
  builds `build-win/sdk/`, holding `bin\cstar.exe` and `toolchain\`. The
  toolchain is llvm-mingw's clang, trimmed to x86-64 C: 300 MB, or 74 MB zipped,
  instead of 738 MB. `cstar.exe` uses that bundled compiler without anything on
  `PATH`; outside an SDK folder it still uses `clang` from `PATH` (SPEC §10). On
  a clean machine the first program takes about 1.5 s, which includes compiling
  the runtime once. The whole Windows suite now runs on this real compiler, and
  the WSL-forwarding test `clang.exe` is gone. See
  [building the Windows SDK](docs/development/building-and-testing.md#building-the-windows-sdk).
- **A native Windows driver, `cstar.exe`.** `make windows` cross-builds
  `build-win/cstar.exe` from Linux or WSL with llvm-mingw
  (`src/platform_win.cpp`; static, Windows 10 and later). Every command
  behaves exactly as on Linux. The Windows rules are in
  SPEC §10: `\` or `/` and drive letters, `<name>.exe` output, the cache in
  `%LOCALAPPDATA%\cstar`, scratch under `%TEMP%`, and `;`-separated
  `CSTAR_PATH`. See [building it](docs/development/building-and-testing.md#building-cstarexe-for-windows).
- **Programs run on Windows.** The runtime's Windows layer
  (`runtime/cstar_rt_win.c`) provides:
  - binary standard streams;
  - a UTF-8 console while a program runs;
  - UTF-8 paths in `open()`;
  - 64-bit file offsets;
  - Windows clocks;
  - an 8 MiB program stack.

  Every test program gives the same output, error text and exit code through
  `cstar.exe run` as on Linux. `make test-windows` runs the whole suite on
  Windows from WSL, compiled by the SDK's own clang. Exceptions are fast on
  Windows too: `setjmp` skips MinGW's SEH unwinding,
  which made 1 million raise/catch 5× faster.
- **HTTP on Windows.** `http_get`/`http_post` use WinHTTP, which is part of
  Windows, so the SDK installs nothing extra for HTTP. Requests and responses
  are byte for byte the same as with libcurl on Linux. Windows' own
  certificate store and proxy settings apply, and a failed connection's error
  text is WinHTTP's (SPEC §5.11.8, §10).
- **New harness check `http_local`** (the suite is now 384 = 369 cases + 15
  checks; it needs `python3`). It runs the HTTP builtins against a local echo
  server (`tests/http/`). The same expected output is checked on Linux and,
  through `make test-windows`, on Windows.

### Fixed
- **`http_post(url, None)` no longer sends the program's standard input.**
  libcurl filled a POST without data from stdin, so piped input could reach
  the server, and a program at a terminal hung waiting for input. libcurl also
  added its own form `Content-Type`. A `None` body is now empty
  (`Content-Length: 0`) with no `Content-Type` unless the caller gives one,
  and a text body is sent as its exact bytes (SPEC §5.11.8). The `http_local`
  check pipes data into stdin to guard against this.

### Changed
- **The version is `0.4.0-preview.1`** (`cstar --version`). The run cache
  re-keys itself, as with every new version.
- **The Linux driver links libstdc++ and libgcc statically, and no longer
  links libcurl**, which it never called. `build/cstar` now needs only glibc.
  The programs it builds still link libcurl for the HTTP builtins.
- **`input()` strips a `\r\n` line ending as well as `\n`, on every OS**
  (SPEC §5.11.2, item 17 of §5.11.5). A Windows console line or a CRLF file
  reads the same as on Linux. Before, Linux kept the `\r`. New case
  `bi_input_crlf`.
- **cstar spells non-finite floats itself:** `nan`, `-nan`, `inf`, `-inf`,
  upper case for `E`/`F`/`G` (SPEC §5.6). Linux output is unchanged; on Windows
  the C library would print `-nan(ind)`.
- **The embedded runtime object is matched by a cpuid fingerprint.** It no
  longer depends on `/proc/cpuinfo`. The driver and the build compute the
  same feature-flag fingerprint (`src/cpu_fingerprint.cpp`), so the check is
  the same on every OS, and a VM no longer looks different from its host.
- **The run cache no longer needs `sha256sum`.** The cache key is hashed by a
  SHA-256 built into `cstar` (`src/sha256.cpp`), identical to `sha256sum` for
  the same bytes, so caching now works on machines without coreutils and is
  disabled only when the cache directory cannot be created (SPEC §10, §11.6).
  New harness check `sha256_builtin`; `no_sha256sum` now proves a second run is
  served from the cache with not even `clang` on `PATH`.
- The driver's operating-system calls live behind one platform layer
  (`src/platform.h`, implemented for POSIX in `src/platform_posix.cpp`), the
  first step of the native Windows SDK (v0.4). Behaviour is unchanged: all 368
  test programs give byte-identical output.

### Documentation
- New [Installing guide.md](INSTALL.md), rewritten for the preview
  packages:
  - each download, with its requirements, updating and uninstalling;
  - the SmartScreen warning;
  - building from source;
  - the VS Code extension on Windows;
  - troubleshooting.

  The docs checker now validates the guide too, and decodes percent-encoded
  link paths (`%20`) the way GitHub does.
- **Every current-version statement says `0.4.0-preview.1`.** SPEC §12 lists
  Windows x64 as supported.

## [0.3.0] — 2026-11-13

The first release under the cstar name (the project was called Pentest before
v0.3). Highlights:

- **Pentest is now cstar**: the `cstar` command, `.cst` source files,
  `index.cst` as the default entry, `$CSTAR_PATH` and the
  `cstar-lang.cstar-lang` editor extension. The old names (`pentest`,
  `.pen`/`.pent`, `$PENTEST_PATH`, the editor's `pentest.*` settings) keep
  working until v0.4.
- **Programs can span files**: `import`/`from` with selective loading, so only
  the declarations a program uses are compiled (Stage 2D, SPEC §14).
- **New builtins**: the HTTP client (`http_get`, `http_post`, `url_encode`) and
  the SIMD vectors (`fvec`, `ivec`, `fvec_fill`, `ivec_fill`, `dot`), for 78
  builtins in all.
- **The v0.3 surface syntax**: `f(x)` calls, `in` for membership and `for`
  binding, `name():`/`name(params):` declarations and `main:`.
- **Faster**: text built with `s += x` inside a function grows in place (it was
  quadratic), and vector loops no longer leak their lane buffers.
- **No open known issues**: `format()` matches Python's padding and grouping, a
  run without a cache leaves nothing in `$TMPDIR`, and `%` on an `fvec` raises a
  `TypeError`.
- **Checked on every change**: 381 tests, the editor smoke test and the docs
  checker run in GitHub Actions CI.

### Changed
- **The CLI is now `cstar`** (the rename from Pentest to cstar begins). The
  old names keep working until v0.4: `pentest` is an alias of the same driver,
  `.pen`/`.pent` sources are still accepted, and `$PENTEST_PATH` is still
  searched after the new `$CSTAR_PATH`.
- Source files use the **`.cst`** extension; modules resolve `.cst` first
  (`<rel>.cst`, then `.pen`/`.pent`, then `__init__.cst`/`.pen`/`.pent`).
- `cstar run`, `cstar build` and `cstar check` **without a file use
  `./index.cst`** (exit 2 if it does not exist).
- **`build` output has no extension**: `cstar build tools/scan.cst` writes
  `./scan` (previously `./scan.pentest`). If that name is an existing
  directory, `build` stops with exit 2 and asks for `-o`.
- `--version` prints `cstar 0.3.0`. The run cache moved to
  `$XDG_CACHE_HOME/cstar/` (`<key>.bin`); scratch folders are `cstar-*`. The
  old `~/.cache/pentest/` is no longer used and can be deleted.
- Error messages name the language **cstar**: `'eval' is not available in
  cstar: …`, `cstar supports only the UTF-8 encoding`, `pow() 3rd argument
  must be positive (cstar does not support negative moduli)`, `chr()
  surrogates are not allowed (cstar strings are UTF-8)`.
- The test programs use `.cst`: all 365 cases in `tests/cases/` and the module
  fixtures in `tests/cases/lib/` were renamed from `.pen`.
- **The VSCode extension is cstar**: id `cstar-lang.cstar-lang`, language id
  `cstar`, grammar `source.cstar`. It opens `.cst` files (and `.pen`/`.pent`
  until v0.4), runs `cstar check` and `cstar run` (falling back to a `pentest`
  CLI), and reads the new `cstar.executable`, `cstar.diagnostics` and
  `cstar.diagnosticsDelay` settings. The `pentest.*` settings and the
  `pentest.run` / `pentest.toggleLineComment` command ids still work until v0.4;
  the settings show as deprecated.
- The editor extension knows the SIMD vector builtins `fvec`, `ivec`,
  `fvec_fill`, `ivec_fill` and `dot` (highlighting, completion, hover, reserved
  names); it now covers all 78 builtins the compiler reserves.
- **Internal names are cstar.** The runtime is `runtime/cstar_rt.{h,c}` (was
  `pentest_rt`); runtime and generated-C names use the `cs_`/`CS_` prefixes
  (was `pt_`/`PT_`, e.g. `cs_value`); the compiler's C++ namespace is `cstar`;
  imported declarations are mangled `__csm<id>_<name>` (was `__ptm`). Older
  entries below keep the old names. A pure rename: every test program gives
  byte-identical output, and the generated C differs only in names.
- `http_get`/`http_post` send `User-Agent: jev-pipeline/1.0 (cstar)` (was
  `(pentest)`).

### Tooling
- GitHub Actions CI (`.github/workflows/ci.yml`): a warning-free build,
  `make test`, the editor smoke test and the docs checker on Ubuntu 24.04, for
  pushes to `main`/`phase-*` and pull requests to `main`.
- `install-vscode-extension.sh` installs `cstar-lang.cstar-lang` and removes
  any other link to the same `editors/vscode` folder (such as the pre-rename
  `pentest-lang.pentest-lang`), which would load the extension twice; it never
  deletes real folders. On Windows it links with a directory junction (Git
  Bash's `ln -s` silently copied), and on macOS it uses `~/.vscode/extensions`
  (it used a folder VS Code does not read).

### Documentation
- **The documentation says cstar**: README, SPEC (now the "cstar Language
  Specification"), contracts, guides, internals and the docs checker use the
  `cstar` command, `.cst` files and today's paths (`./<base>` build output,
  `$XDG_CACHE_HOME/cstar/`, `$CSTAR_PATH`). The legacy names appear only as
  legacy notes; the m1 contract's CLI section is marked superseded by SPEC §10.
- SPEC §5.11.9 specifies the SIMD vector builtins `fvec`, `ivec`, `fvec_fill`,
  `ivec_fill` and `dot` (operators, lanes, every message), and SPEC now counts
  **seventy-eight** builtins (it said seventy, missing the network and vector
  builtins).
- Known issue #10 added: `%` on an `fvec` returns wrong values instead of the
  `TypeError` that float `%` raises.
- New: [quick reference](docs/guide/quick-reference.md), the whole language and
  all 78 builtins on one page.
- New: building and testing from Windows through WSL
  ([getting started](docs/guide/getting-started.md#windows-wsl)). A new
  `.gitattributes` keeps line endings LF on every OS; CRLF checkouts broke the
  test harness.
- Corrected: suite counts (372 checks = 365 cases + 7; 1294 smoke checks) and
  builtin counts (78) in the README and guides; the "no third-party
  dependencies / no networking / only libc + libm" claims (programs link
  libcurl for the HTTP builtins), including SPEC §2, §11 and §12 wording; links
  to `examples/` and `extras/` files that are not in the repository (the
  README quick start and getting started now use inline programs). `build/`
  and `scan.log` are no longer tracked.
- Reorganised the documentation into a navigable tree under `docs/`
  (`guide/`, `reference/`, `contracts/`, `internals/`, `performance/`,
  `development/`, `history/`) with an index at [docs/README.md](docs/README.md).
- New: getting started, language tour (executable samples), CLI reference,
  builtins guide, errors and diagnostics, gotchas, specification map, known issues,
  architecture, code generation, runtime internals, performance overview, building
  and testing, benchmarking, editor-extension and documentation guides, history,
  and this changelog.
- Rewrote `README.md` as a short landing page. Updated the `SPEC.md` header and
  §1 status; section numbers are unchanged.
- Corrected: README test counts (320/316 → 368 checks = 361 program cases
  + 7 extra checks; the suite grew with the regression cases below);
  SPEC §6.10 claim that
  `except Exception:` catches everything; SPEC §10 `build` output location
  (current directory, not next to the source); `OPTIMIZATION` references to
  git-ignored local files.
- Moved documents (old → new), with every reference in sources, scripts, the
  editor extension and results files updated:
  `docs/M1-SEMANTICS.md`, `M2-2A/2B/2C-SEMANTICS.md` → `docs/contracts/m*-semantics.md`;
  `docs/VARIABLE-ACCESS.md` → `docs/reference/cross-scope-access.md`;
  `docs/OPTIMIZATION.md`, `docs/BASELINE-*.md` → `docs/performance/`;
  `docs/DESIGN.md`, `docs/M2-2B/2C-PROGRESS.md` → `docs/history/`.
- New [modules guide](docs/guide/modules.md); SPEC §14 is the normative
  modules/imports contract. Updated the language tour, CLI reference, errors
  catalogue, gotchas, spec map, architecture, code-generation, performance and
  history pages for imports and selective loading.

### Added
- **Modules and selective imports (Stage 2D).** A program may be
  split across files with `import m`, `import m as x`, `from m import a` and
  `from m import a as b`; specifiers are dotted (`import lib.toolkit` binds
  `toolkit`). Resolution tries the importing file's directory, the working
  directory, then `$PENTEST_PATH`, accepting `<path>.pen`, `<path>.pent` and
  `<path>/__init__.pen`. The linker parses each module once, rejects circular
  imports, renames imported declarations to collision-free internal names,
  rewrites importer references, flattens top-level code in import order, and
  drops imported `main:` blocks. `run`/`build` prune imported declarations that
  are unreachable from the entry program **before** semantic analysis and
  code generation, so unused library code is never analysed, emitted or
  compiled; `check` is strict and validates everything. There is no runtime
  module object, lazy stub or lookup — imported calls are ordinary static
  calls, and a program without imports takes a zero-cost fast path. Run-cache
  keys include every imported module's source. Regression:
  `tests/cases/imp_*`, `lib/*`; suite **368 checks = 361 program cases + 7
  extra checks**.
- **First-class SIMD vector types `fvec` (float64 lanes) and `ivec`
  (int64 lanes)**, with five call-only builtins following the original-15
  pattern (arity checked at compile time, direct `pt_builtin_*` lowering):
  `fvec(items)`, `ivec(items)` (strict: int/bool elements only),
  `fvec_fill(n, v)`, `ivec_fill(n, v)`, `dot(a, b)`. Both types are full
  citizens of the object model: iteration, indexing (negative included),
  item assignment, elementwise `==`, truthiness, list-style display
  (`[1.0, 2.0]`), `type()`/`len()`, `sum`/`min`/`max` fast paths,
  `unhashable type: '<t>'`, and GC-leaf heap objects on 64-byte-aligned
  buffers (the sweep frees the lane buffer). Mixing rules: `fvec` combines
  with any numeric scalar (float64), `ivec` only with `int`/`bool`; a
  length mismatch raises `ValueError: fvec length mismatch` (likewise
  `ivec`) before any element is touched, and `fvec`+`ivec` raises the
  standard `unsupported operand types` TypeError. Regression:
  `tests/cases/fvec_basics.pen`, `fvec_ops.pen`, `ivec_ops.pen`,
  `fvec_errors.pen` (26 error surfaces); the suite is now
  **368 checks = 361 program cases + 7 extra checks**.
- `dot(a, b)` — lane-accumulated inner product (fvec: documented tree/FMA
  reduction; ivec: wrapping sum, associative so lane order is unobservable).
- Compile flag baseline raised: generated programs build with
  `clang -std=c11 -O3 -march=native` (was `-O2`). No `-ffast-math`, ever —
  bit-parity with Python is a contract, and the full suite is unchanged.
- `tests/check_docs.py` — runs every documentation code sample against
  `build/pentest` and checks all relative Markdown links and anchors.

### Changed
- **`slice_ops` and `mixed_num` gaps closed (55.95×/44.62× → 1.12×/1.17× C,
  REPS=15 on the gap-hunt machine and flags).** Slices now use copy-on-write
  `pt_seqbuf` views (`items`/`stride`, detach on write) instead of an
  element-by-element copy, with compact sequence objects, inline
  index/`len` fast paths and branchless index normalization. A whole-lifetime
  int-only list proof plus a flat-list sub-proof keeps `xs[i]` and the
  surrounding accumulator arithmetic in native `int64` lanes, and a lazy
  ephemeral-slice pass turns a slice read only through `target[idx]` in the
  same block into one normalized span plus fused direct reads (shared raw
  view fields, derived `ceil(count/step)` spans for equal bounds). Mixed
  numeric code keeps `float(<int64>)` as the exact cast, guards
  `int(<float>)` for the language's out-of-range `ValueError`, uses the exact
  int64/double ordering helper for mixed comparisons, and routes float
  multiply through `pt_nfmul`'s empty-asm barrier so no FMA contraction
  changes a rounding. `slice_ops` 192.5 → 3.06 ms (C 2.73 ms);
  `mixed_num` 1717 → 38.9 ms (C 33.25 ms); outputs unchanged (the slice twin
  auto-vectorizes, the mixed twin unrolls with FMA and an unchecked cast, so
  the residual is the language's bounds/type/error and rounding parity).
  Gates: 368/368 tests, 39/39
  speedtest pairs byte-identical, 115 lazy-slice differential programs and
  20 mixed-lane differential programs identical to their disabled-pass
  baselines; see `speedtest/results/GAP-CLOSURE-2026-10-21.md`.
- **Cold-start speed: the first `run`/`build` no longer recompiles the
  runtime.** `make` precompiles `runtime/pentest_rt.c` with exactly the flags
  the driver uses on demand (`clang -std=c11 -O3 -march=native -c`) into
  `build/pentest_rt.o` and embeds that object in `build/pentest`, next to the
  runtime sources. A cold cache installs and links it instead of spending
  ~6 s in clang on 8k lines of runtime: an empty-cache `run` drops from
  **6.5 s to 0.21 s** on the development machine (warm stays ~0.01 s), and
  cold `build` from ~6.5 s to ~0.23 s. Because `-march=native` machine code
  is CPU-specific, the build host's `/proc/cpuinfo` `flags` line is embedded
  too: any mismatch (a binary copied to another machine, kernel-masked
  features) silently falls back to the previous compile-and-cache path, and
  a missing `sha256sum`/unwritable cache degrades the same way. The
  runtime-object cache key now also includes the current CPU's `flags` line,
  so a cache shared across machines cannot serve an object built for another
  ISA. Cost: one ~6 s runtime compile per `make` and ~290 KB in the binary;
  no change to generated code (the 37 speedtest twins remain byte-identical).
- **BREAKING: `import` and `from` are now reserved keywords** (they begin an
  import declaration; §3.5). Programs using either as an identifier no longer
  parse. `as` was already reserved. This lands with the Stage 2D module syntax
  above.
- **BREAKING: a global variable and a global function may share a name
  (separate namespaces).** A bare `a` reads the variable and a call `a()`
  reads the function, so the two are syntactically disjoint and the M1
  single-namespace rule is retired: a bare
  read `a` resolves the **variable** first, a call `a(...)` resolves the
  **function** first, `global a` redirects only the variable side, a top-level
  `for` target may reuse a function's name, and `variable.global a` reaches
  the shared variable. `name 'f' is already declared as a function` now fires
  only for a `class` sharing a function's name (classes are constructed by
  calling them; a same-named function would shadow the constructor) and for nested
  declarations colliding with a parameter/local or being assigned (real
  storage collisions, unchanged). Reads/writes of the shared name compile to
  the same code as before for every previously-valid program — only the
  eagerly-rejected programs changed — so there is **no performance impact**;
  generated C for the existing corpus is unchanged. Hardened: a read-only
  `global x` (never assigned anywhere) now registers the module slot, so it
  trips the used-before-assignment guard at runtime instead of failing codegen
  with an undeclared `pt_g_x`. Regression: `tests/cases/ns_fn_var_shared.pen`
  (16-line matrix: both declaration orders, loop target, `global`,
  function values, in-function reads), `err_class_fn_shared_name.pen`;
  `err_conflict_function` / `err_func_loop_var` retired into the positive case.
- **BREAKING: function syntax overhauled — calls and declarations are
  parenthesised like Python, `in` is membership/binding, and the `function`
  keyword is gone.** Declarations are now `name():` (no parameters) or
  `name(p1, p2 = 1):`, class methods are `__init__(self, x):`, and the entry
  block is `main:` (was `main():`). Calls use parentheses with
  comma-separated arguments — `f(x, y)`, zero-arg `f()`, named
  `f(name=value)`, methods `p.step(i)`, builtins `print("hi")` /
  `isinstance(x, int)` — and chain right: `print(type(a))`. A bare name is a
  read, never a call, which is what lets one name be both a global variable
  and a global function (§5 above). The `->` spelling is retired as an
  operator entirely (it served as the pre-0.3 loop binder and then as the
  call operator) and now yields the targeted diagnostic
  `'->' is not an operator; call with 'f(args)'`. The old membership and
  `for`-loop binder `->` moved to `in` (`if x in range(5):`,
  `for i in range(3):`, `for item in collection:`, `x in y`).
  The AST (`Call`/`MethodCall`/`FuncDecl`), semantic analysis and code
  generation are byte-for-byte unchanged, so this is a front-end-only change
  with **no performance impact by construction**; the full corpus (368
  checks),
  all 37 speedtest C twins (byte-identical output), the specification, guides
  and the VS Code extension (grammar, snippets, completions, hover) were
  migrated together. Old syntax now yields targeted diagnostics
  (`'function' keyword was removed; declare with 'name():' or 'name(params):'`,
  `'name:' is not a declaration; declare with 'name():' (no parameters) or
  'name(params):'`, `expected 'in' after loop variable`,
  `expected ':' after 'main'`).
  **Recommended version bump: 0.2.1 → 0.3.0 (breaking).**
- **Vector lane buffers are recycled, not re-faulted.** Swept buffers of
  ≥ 64 KB are parked in an exact-size reuse pool and handed straight back
  out by the next `pt_vec_alloc` of the same capacity (removing the
  per-statement `mmap`/`munmap`/page-fault round-trip that dominated fused
  kernels on 64 MB working sets), and `pt_vec_alloc` no longer zero-fills
  the buffer — every producer fills `[0, len)` and nothing reads past
  `len`, so the extra full pass was dead work.
- **SIMD is now first-class, not hoped for.** The vector runtime operators
  and the new fused kernels are written as explicit clang vector-extension
  lanes (`pt_vd`/`pt_vi`, `PT_VW` = 8/4/2 int64/double lanes per
  AVX-512/AVX2/baseline, plus a scalar tail) instead of relying on the
  auto-vectorizer: one instruction stream per op covers every element, and
  per-element arithmetic is bit-for-bit the scalar operators' (wrap,
  division/modulo edges, same error classes and lines).
- **Expression fusion (Halide/XLA-style intermediate elimination).**
  `analyze_native_fvecs()` runs the same fixpoint discipline as the
  native-int lane and proves which slots only ever hold `fvec`/`ivec`
  values; an elementwise assignment over proven slots (`+ - *` and
  `+= -= *=`, scalar operands broadcast from the int lane or literals)
  then collapses to ONE fused kernel loop — operands hoisted and read
  exactly once, one result allocation, guaranteed lanes, scalar tail —
  instead of one heap temporary per operator. v1 scope: local and global
  slots; `/` `%`, params, cells and try-functions stay on the dynamic path
  (which is itself SIMD). Emission re-checks the proof against the final
  maps, so a slot that ever receives an unshaped write simply does not
  fuse. Regression: fused-vs-scalar bit parity in `fvec_ops.pen` /
  `ivec_ops.pen` (14 fused kernels across the two).
- SIMD primitives (`memcpy` lane loads/stores, `PT_VD_SPLAT`/`PT_VI_SPLAT`
  broadcasts) live in `runtime/pentest_rt.h`, so generated C uses the same
  splats as the runtime.
- **Native int-lane function twins (call-heavy code ~21× faster).** The
  native-int lane previously stopped at the function boundary: a param is a
  runtime-typed `pt_value` and a user call returns one, so a pure-int function
  like `fib` paid the full dynamic machinery per invocation (bound vector,
  local slots, tag dispatch, boxing). A function whose every binding the
  analysis proves int-only — params guaranteed int by the call site, all
  locals in the lane, all returns int-shaped, definite return — is now also
  emitted as `static int64_t pt_fn_<name>_i(int64_t …)` whose body is plain C
  int64 arithmetic; static call sites with all-int-shaped positional
  arguments call the twin, everything else (floats, strings, named args,
  defaults, first-class values) keeps the unchanged dynamic entry point, so
  semantics are bit-identical by construction. `fib(38)`: 15.2s → 0.26s
  (within ~10% of a clang `-O2` C twin; the old comparison ran C at `-O0`).
  A 10M-iteration in-function sum loop: 0.67s → 0.031s. Regression:
  `tests/cases/twin_int_lane.pen` (twin/dynamic parity across every routing).
- The shadow-stack frame and GC protect-stack push/pop
  (`pt_frame_begin/end`, `pt_gc_protect/unprotect`) moved from cross-object
  calls into `static inline` header fast paths (same treatment as
  `pt_guard`/`pt_truthy`); behaviour identical, ~10% off call-heavy code.
- **Text-chain fusion: formatted output builds in one buffer.** A `+`
  chain whose parts are *all provably text* — string literals and `str()`
  calls, nothing else (a bare operand could carry a non-text value, so
  the dynamic path keeps its exact operand-type error) — now compiles to
  one `pt_sb` stack buffer (`runtime/pentest_rt.h`): literals copy
  straight in, proven-int `str()` arguments format straight in via
  `pt_sb_puti` (the display path's digit code — `str(int)`'s exact
  spelling, no intermediate heap text), other `str()` results materialize
  once and append. The value tail (`s = a + b + c`) becomes ONE heap text
  (`pt_sb_finish`) instead of n−1 concatenations; the write tail
  (`f.write(<chain>)`) hands the buffer to `pt_file_write_buf` — one
  `fwrite`, zero heap traffic — with the receiver's checks in the dynamic
  branch's order and a non-file receiver routed through `pt_call_method`
  on the materialized text (every error byte-identical). An
  all-literal/all-int-lane chain is also alloc-free, so the loop
  back-edge safe point elides. Fused chains allocate fewer intermediate
  objects than the unfused form, so a program can only hit an
  out-of-memory condition at different points in its (unchanged) output.
  `io` (600k formatted records × write/close/reopen/read ×4 reps):
  3.95 s → 0.27 s — from 8.4× *behind* hand-written C (`fprintf` per
  record) to 1.3× *ahead of* the fastest C form (one preformatted
  `fwrite`).
- **Whole-file reads fill one registered block with one `fread`.** A
  `read()` on a seekable file sizes itself with `fstat`/`ftell` and reads
  directly into the destination block (no growing raw buffer, no second
  copy, no zeroing pass — the payload is fully written before any read);
  text mode then runs the unchanged validating decode. Where no byte can
  ever need pushing back (no newline stop, no code-point size bound) the
  old per-byte `getc` loop — one call + stdio lock *per byte* — became a
  chunked `fread`; `readline`/`read(size)` keep the precise byte loop,
  on `getc_unlocked`.
- **Instance fields are inline, one allocation per object.** The first
  two attributes of an instance live in the object's own GC block (a
  compact key+value tail beyond `pt_obj`, which stays small for every
  other kind) instead of two extra mallocs (`attrs.e` + `attrs.slots`):
  `pt_getattr`'s common path is a ≤2-entry linear scan whose keys compare
  by storage pointer (merged `.rodata` name literals), with no hash and
  no probe. The inline area is append-only — a delete tombstones and
  never reuses — so `vars()`/`dir()` keep exact insertion order across
  inline+spill; a third field spills into the ordinary table, marked and
  swept exactly as before. `ptrlist` (1M-node traversal): 2.83 s →
  1.50 s (cache-resident instruction cost 367 → ~122 ns/step).
- **Loop-body temp-clear DCE.** Emission is A-normalized — every temp is
  assigned before its next read — so the statement-tail `pt_unset()` is a
  dead store on a loop's back-edge path, and a shadow-frame slot holding
  a stale pointer is only ever *marked* at a collection, never
  swept-then-read. Inside loop bodies the eager clear is therefore
  skipped (§7.3 collection timing unchanged; at most one extra iteration
  of garbage is pinned). Six cross-object calls drop out of every hot
  loop in the language.
- **Cross-tag `==`/`!=` fast path** (`pt_eq_f`/`pt_ne_f`): any
  different-tag pair except the int/float mixture (which compares by
  value) answers inline — `cur != None` in a traversal loop is two tag
  loads and a branch — and `pt_value_eq` gained a same-storage fast path
  for text/bytes (identical buffer pointer + length skips the `memcmp`).
  `pt_gc_maybe` (the loop-back-edge safe point) is likewise a header
  `static inline` threshold check with the cold collector call out of
  line.
- **The speed waves: closing the speedtest gaps.** Eight waves of
  language/core fixes against the 37-case speedtest suite (each case
  has a hand-written C twin; every wave re-verified byte-identical
  output against C), documented in full in
  [docs/performance/optimization.md](docs/performance/optimization.md)
  §14. Highlights: an int-lane **joint fixpoint** (slot lanes and
  int-returning twin callees proven together) plus a native-int
  `switch` lowering put `divmod`/`call_direct`/`branchy` at C parity;
  an **instance-method inline cache** (four guarded resolution, cached
  entries pinned as GC roots) and **C-stack bound vectors** (≤ 64
  slots) took the hash/bound-method/malloc tax off every hot `p.step()`;
  the sweep now **parks dead GC blocks in exact-(size, kind) buckets**
  and `pt_gc_new_full` hands them straight back (no malloc/free round
  trip per cell or list object); text `s = s + chunk` loops concatenate
  **in place** with amortized growth and code-point queries are
  **memoized** per (payload, length, generation) — `text_build` 2.2×;
  a **float lane** (slots proven `PT_FLOAT` run as plain `double`)
  — `float_loop` 2.02×; a **definite-assignment guard elimination**
  drops used-before-assignment `pt_guard`s and used-flag stores the
  proof makes dead — `class_ops` −19%; statically-proven
  **instance-method inlining** (`analyze_method_inlines`/`emit_inline_method`,
  dynamic emission on re-entry) — `class_ops` 271.7 → 148.2 ms (1.83×,
  the C gap ~150× → ~38×); and **text/bytes blocks join the reuse
  pool** (TEXT/BYTES are now swept-parked, re-registered in the tset
  with a bumped generation on reuse, pool capped at 16 MB of parked
  bytes since text payloads are unbounded) — `text_ops` 1.35–1.65×
  (1.346× under `-falign-functions=64`, i.e. a behavioural win, not
  code layout), `sort_text` 1.23×. After all eight: `text_ops` ~15–17×
  from C (was ~24×), `class_ops` ~38× (was ~150×), `text_build` ~2.5×
  faster than the pre-wave compiler; every other case at parity or
  unchanged. Measurement methodology (interleaved min-of-N A/B on a
  pinned CPU, and the ±10% code-layout envelope that makes
  single-digit deltas unattributable) is documented in §9 of the same
  document.

### Fixed
- **`format()` zero padding did not regroup** (known issue #7):
  `format(42, "08,")` gave `00000042` where Python gives `0,000,042`. A
  differential against Python 3.12 (5,705 value/spec pairs) found the same
  padding step also wrong elsewhere:
  - zero or `=` padding went before a float's `-` sign
    (`format(-42, "08.2f")` → `00-42.00`, now `-0042.00`);
  - an explicit fill or alignment next to the `0` flag was overridden
    (`format(42, "*>05")` → `00042`, now `***42`);
  - the `0` flag was ignored for text and `c` (`format("ab", "05")` → `ab000`);
  - width, precision and fill counted bytes, not code points — a precision
    could cut a UTF-8 sequence in half;
  - `format(5, "<<3")` and non-ASCII fills were rejected;
  - an `f` result longer than 159 characters (`format(1e300, ".0f")`) died
    with `out of memory`.

  Both numeric paths now use one layout ported from CPython, and the grid
  matches Python everywhere except `bool`, which formats as its text by design
  (SPEC §5.11.3 rules, §5.11.5 item 16). Regression case `bi_py_format_pad`,
  whose expected output was generated by Python.
- **A `run` that could not cache left its binary in `$TMPDIR`** (known issue
  #8). Without `sha256sum` or a usable cache directory, the driver now unlinks
  the binary and its scratch directory and `exec`s the program from the open
  descriptor (`fexecve`). The process is still replaced, so pid, signals and
  exit status are as before. Harness check `cacheless_cleanup`.
- **`%` on an `fvec` returned wrong values** (known issue #10):
  `fvec([5.0]) % fvec([2.0])` gave `[2.5]`, and a scalar on the left
  multiplied. It now raises the scalar `TypeError`
  (`unsupported operand types for %: fvec and fvec`), checked on the types
  before lengths or zero divisors; `ivec %` is unchanged. Regression case
  `rt_fvec_mod`.
- **Text built with `s += x` / `s = s + x` inside a function was quadratic**
  (known issue #9). The in-place append only applied when the text was used
  through `len()`, so returning, printing or testing it made every append
  copy the whole text. The compiler now also accepts reads that cannot keep
  the buffer (comparisons, `in`, `print`, `.ends_with`, …) and reads after
  the last append (such as `return s`): 400,000 appends in a function went
  from 4.9 s to 0.01 s. Sharing patterns keep copy semantics; regression case
  `txt_build_amortized` and harness check `text_build_grow`.
- **Vector lane buffers were invisible to the GC, so arithmetic loops leaked
  them and re-faulted a fresh buffer every statement.** `pt_gc_bytes` only
  counted the ~250 B `pt_obj` header, never the (up to 64 MB) lane buffer, so
  a loop churning large vectors never crossed the 1 MiB collect floor: no
  collection ran, garbage vectors were never swept, their buffers never
  recycled — every statement leaked + `mmap`'d + page-zeroed a fresh 64 MB
  buffer inside the timed loop (~2 GB leaked by the end of a 30-rep run).
  A vector's buffer now counts as registered bytes (added in `pt_vec_alloc`,
  subtracted on sweep), so the collector sees the pressure and sweeps garbage
  vectors at safe points. Combined with the reuse pool (below), this takes
  fused `chain3` from ~1.4× behind hand-fused single-pass C to parity.
- `fvec`/`ivec` values were missing from `pt_gc_mark_value`'s heap-tag
  switch when the types first landed: `collect()` could sweep live vectors
  and the next read observed freed lane buffers (caught by
  `fvec_basics.pen`'s GC section before release).
- **Open files and iterators were swept while still referenced.**
  `PT_FILE` and `PT_ITERATOR` values were missing from
  `pt_gc_mark_value`'s heap-tag switch: neither has members to trace (leaf
  kinds), but their *blocks* still need marking, and the sweep closes a
  file / frees an iterator's source when it reclaims the block. Any
  program that held an open file (or an `iter()` result) across a
  collection lost it — the file handle closed out from under it
  ("I/O operation on closed file"), the iterator's source was freed.
  Small programs never crossed the 1 MiB collect floor, which is why the
  suite never caught it; the hpcbench `io` workload did. Both tags now
  mark like every other heap object, with `tests/cases/gc_roots.pen` as
  the regression.
- **GC use-after-free on heap text/bytes (silent corruption).** `pt_concat`
  and every other string-producing path registered its buffer under the
  *value* tag (`PT_STRING`/`PT_BYTES`) instead of the *GC block* kind
  (`PT_GC_TEXT`/`PT_GC_BYTES`), so the collector's payload set never saw
  the buffer and any collection that ran while a concatenated string was
  still referenced **freed it**. Programs that allocated more than ~1 MiB
  of text (e.g. `s += "x"` loops) hit use-after-free; small programs stayed
  under the GC threshold, which is why the suite never caught it. All
  `pt_gc_buf` sites now pass the proper kind. Regression:
  `tests/cases/gc_text_liveness.pen` (segfaults on the old runtime).
- `print()` built a heap display buffer (malloc/free) per argument; the five
  common scalar cases (int/float/bool/None/text) now format without any
  allocation — ints through an `snprintf`-identical itoa, into a runtime-owned
  256 KB line buffer flushed with a raw `write(1)` (per-line flush on a TTY
  for Python `line_buffering` parity; `atexit` and pre-`input`/pre-crash
  flushes keep output order byte-identical). 1M `print(a)`: 0.21s → 0.069s on
  the reference machine — faster than a C `printf` reference loop. Complex
  types (list/map/…) keep the display-buffer path.
- A second (and every later) named `except` clause after a non-matching first
  one died with `except expects a class, got unset`: the later clauses'
  condition setup was emitted inside the previous clause's body instead of a
  lazily-evaluated `else` block (`Emitter::emit_try` in `src/codegen.cpp`, the
  same pattern `elif` already used). Later clauses are now only evaluated when
  every earlier clause failed. Regression: `tests/cases/try_multi_named.pen`
  (third-clause match, rethrow, bare tail, cond laziness).
- `int("x")` / `float("x")` bypassed `try`/`except` and skipped `finally` — the
  runtime printed to stderr and exited. Both now raise catchable `ValueError`s
  through the normal throw path; uncaught output is byte-identical and
  `finally` runs on the unwind edge. Regression: `bi_py_parse_catch.pen`,
  `rt_bi_parse_finally.pen`.
- `float([])` raised `RuntimeError`; it now raises `TypeError`, matching
  `int([])` and SPEC §6.10's builtin argument-type errors.
- A missing `sha256sum` killed the driver with SIGPIPE (exit 141) mid-compile
  and left an empty `pentest-hash-*` file behind. The cache-key write now
  ignores SIGPIPE, so the write fails with `EPIPE`, caching is silently
  disabled and every run compiles (SPEC §10). CLI check (e) `no_sha256sum` in
  `tests/run_tests.sh`.
- `format()` thousands grouping counted from the left (`format(1234567, ",")`
  → `123,456,7`; correct only when the digit count was a multiple of three),
  and the `,` option was rejected after an explicit width
  (`">12,"` → `Unknown format code ','`). Grouping now counts from the right
  and `,` parses in the grammar position `[width][,][.precision][type]`
  (SPEC §5.11.3). Regression: `bi_py_format_group.pen`, outputs identical to
  Python.
- The editor extension's hover documented `Exception` as the "base catchable"
  class and `RuntimeError` as "catch-all"; both now state exact-class matching
  per SPEC §6.10. Smoke suite: 1230 → 1234 checks.
- `examples/functions.pen` compiled again: its helper `sum` collided with the
  builtin `sum` reserved in `0.2.1`; renamed to `add`.
- `editors/vscode/test/smoke.js`: the snippet-description check now looks for the
  renamed doc (`cross-scope-access`).

### Known issues
See [docs/reference/known-issues.md](docs/reference/known-issues.md): the six
issues found during the documentation pass are fixed (above), and so are the
four recorded after them (#7 `format` zero-padded grouping, #8 the cache-less
`program` left in `$TMPDIR`, #9 quadratic text building, #10 `fvec %`). No
known issue is open.

## [0.2.1] — 2026-10-15 … 2026-10-16
Commits `86deffe`, `c1aa8a7`, `db2d029`.

### Added
- **Optimisation lane**: native-int specialisation (straight-C loops, no-flag
  reads, `for … -> range()` targets in the lane), dynamic numeric fast paths,
  GC safe-point elision for allocation-free loops, run/`rt-*.o` artifact caches,
  pin poisoning.
- **Cross-scope variable access**: `variable.global a`, `variable.parent a`,
  `variable.<function> a` — read, write, compound-assign and destructure bindings
  in other scopes with one shared storage per binding.
- **Builtins**: `input()`, `time()`, `clock()`; and the Python-parity set — 43
  implemented names (`abs` … `zip`, including `open()` with file methods, `iter`/`next`,
  `bytes`, reflection, `format`, `sorted`, `round`, `pow`, `divmod`), nine
  always-failing stubs, and compile-time rejection of `eval`/`exec`/`compile`.
- Exception classes `StopIteration`, `FileNotFoundError`, `OSError` (twelve total).
- VSCode extension: hover provider, builtin/qualifier completions, snippets.

## [0.2.0-m2c] — 2026-10-15
Commits `e506be8` … `dcf1c71`.

### Added
- **Garbage collection**: non-moving mark & sweep with shadow-stack roots and safe
  points; `collect()` builtin. Peak RSS on leak-heavy benchmarks falls from up to
  344 MB to the ~12 MB floor.
- **Exceptions**: `try`/`except`/`finally`/`raise`/`as`; nine builtin classes;
  every runtime error is a catchable instance with its message unchanged; uncaught
  output byte-identical to earlier releases.
- **Classes**: `class` with methods, `__init__`, dynamic attributes, bound methods
  (named arguments supported), `is`/`is not`, and `<class C>` / `<C instance>` /
  `<method 'm' of C>` displays.
- 23 acceptance cases; VSCode extension parity.

## [0.2.0-m2b] — 2026-10-14
Commits `59666cd` … `21e665d`.

### Added
- The VSCode extension (highlighting, completion, snippets, live diagnostics, Run button) first appears in the checkpoint that starts this entry (`59666cd`).
- **Collections**: `list`, `map`, `set`, `tuple` with literals, indexing, slicing,
  index assignment, iteration, membership and Python-style methods.
- **Text and bytes**: code-point semantics for `text`, `b"…"` literals, `encode`/
  `decode`; the type previously called `string` is now `text`.
- Destructuring (including `*rest`) and comma-join.
- **Function overhaul**: defaults (evaluated per call), named arguments,
  `*args`/`**kwargs`, function values, nested functions and closures,
  `global`/`nonlocal`, a uniform function ABI.
- Builtins `len str int float bool type encode decode set`.
- 74 collection and 35 function acceptance cases; VSCode extension parity.

### Changed
- `string` renamed `text` in `type()` and messages (approved change); using a
  function name as a value is now legal (the M1 error was retired).

## Stage 2A — 2026-10-13
Landed inside the first M2 checkpoint (`59666cd`).

### Added
- `if`/`elif`/`else`, `while`, `for … -> …`, `switch`/`case` (with `case *:`),
  `break`, `continue`, `pass`; `**`, `& | ^ ~ << >>`, membership `->`, the
  conditional expression, `and`/`or`/`not`, eleven compound assignments;
  the `range()` builtin.

## [0.1.0-m1] — 2026-10-13
Commit `37c194a`.

### Added
- The strict core: `.pen` scripts compiled through C to native executables; `int`,
  `float`, `bool`, `string`, `None`; arithmetic and comparison; functions, `return`,
  forward references; the special `main():` block and the script-style execution
  model; the four comment forms; `print`; compile-time errors with carets and
  runtime errors with line numbers and exit codes; the `run`/`build`/`check` CLI with
  a content-hash cache; the test harness and benchmark harness.
