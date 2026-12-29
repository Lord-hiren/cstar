# cstar

cstar (formerly Pentest) is a Python-like programming language for cybersecurity tooling —
scanners, parsers, network utilities and automation — that **compiles to
native executables**. You write short, readable `.cst` scripts (indentation
blocks, functions, collections, classes, exceptions, a `main:` block); the
`cstar` toolchain translates them to C and builds a standalone Linux or Windows
executable, so your tools run fast and ship as a single file with no
interpreter to install.

**Version `0.7.0`** · Linux x86_64 and Windows x64 · toolchain in
C++17, runtime in C11 · one third-party library on Linux (libcurl, for the HTTP
builtins; Windows uses its own WinHTTP).

> **Status.** The language core is complete: control flow, collections,
> text/bytes, functions and closures, classes, exceptions, garbage collection,
> cross-scope variable access and 92 builtins (43 Python-parity), including `args()` and `env()` for the
> program's arguments and environment, `json_text()` and `json_parse()` (JSON
> written and read exactly as Python's `json.dumps` and `json.loads` do), TCP sockets
> (`tcp_connect()`, `tcp_listen()`), an event loop (`run_loop()`, `after()`, `every()`)
> and an HTTP server on it (`http_app()`).
> **New in `0.7.0`:** native Windows support with its own C compiler,
> and ready-made packages: a Windows setup program and zip (winget id
> `cstar.cstar`), a Linux `.deb` and `.tar.gz` ([INSTALL.md](INSTALL.md));
> native interop: C functions, calls into C libraries and raw memory
> ([guide](docs/guide/native-interop.md)); JSON, TCP sockets, an event loop and an
> HTTP server; background programs with `cstar start` ([guide](docs/guide/processes.md));
> packages with `cstar.toml`, `cstar install`, `cstar add` and `cstar new`
> ([guide](docs/guide/packages.md)); `args()` and `env()`; source files saved by
> Windows tools (UTF-8 with a BOM) are accepted.
> **New in `0.3.0`:** the cstar name (`cstar`, `.cst`), multi-file programs —
> `import`/`from` with selective loading ([guide](docs/guide/modules.md), SPEC
> §14) — the HTTP client and SIMD vector builtins, and the `()` call-syntax
> overhaul. Not yet: generators, inheritance, a standard library and targets
> other than Linux x86_64 and Windows x64. No known
> issue is open — see [known issues](docs/reference/known-issues.md) for the
> record.

## Quick start

**To install a ready-made build** (a Windows setup program or zip, a Linux
`.deb` or `.tar.gz`), see **[INSTALL.md](INSTALL.md)**.

To build from source: Linux x86_64, `clang`/`clang++` (developed with clang 21;
14+ is the stated minimum), GNU `make` and the libcurl dev headers. More detail
is in [getting started](docs/guide/getting-started.md).

```bash
make                                    # builds build/cstar
echo 'print("Hello, cstar!")' > hello.cst
build/cstar run hello.cst               # compile (cached) and run
build/cstar build hello.cst && ./hello  # writes ./hello, then runs it
build/cstar check hello.cst             # parse + analyse only
make test                               # 403 checks (about a minute; needs python3)
```

## A taste of the language

Collections, methods, destructuring and `text` with code-point semantics:

```python
main:
    hosts = ["web1", "web2"]
    hosts.append("web3")
    first, *rest = hosts
    print(first, len(rest))
    ports = {"http": 80, "https": 443}
    print(ports["https"], ports.get("ftp", 21))
    print(len("héllo"), "héllo"[1])
```

Output:

```text
web1 2
443 21
5 é
```

Closures, default and named arguments:

```python
make_adder(n):
    add(x, by = 1):
        return x + n + by
    return add

main:
    add2 = make_adder(2)
    print(add2(10))
    print(add2(10, by = 5))
```

Output:

```text
13
17
```

Classes, exceptions, identity and the garbage collector:

```python
class Host:
    __init__(self, name):
        self.name = name
        self.up = False

    probe(self, port):
        self.up = port == 443
        return self

main:
    h = Host("web1").probe(port=443)
    print(h.name, h.up, h is h)
    try:
        h.nope
    except AttributeError as e:
        print("caught:", e)
    print(collect() >= 0)
```

Output:

```text
web1 True True
caught: AttributeError: 'Host' object has no attribute 'nope'
True
```

Cross-scope variable access (`variable.global`, `variable.parent`,
`variable.<function>`):

```python
target = 1

reader():
    print("global:", variable.global target)
    variable.global target = 2

box():
    counter = 0

    bump():
        variable.parent counter += 1

    bump()
    bump()
    print("shared:", counter)

main:
    reader()
    print(target)
    box()
```

Output:

```text
global: 1
2
shared: 2
```

Continue with the [language tour](docs/guide/language-tour.md).

## Highlights

* **Script-style execution.** Top-level statements run in order; `main:` runs in
  place; function declarations are discovered first, so forward references work.
* **Dynamic values, compile-time checks.** Arity, named arguments, reserved names
  and undefined names are compile errors with `file:line:col` and a caret; all
  semantic errors are reported together.
* **Runtime errors are exceptions.** Catchable with `try`/`except`/`finally`; if
  uncaught they print `file:line: runtime error: …` and exit `1`.
* **Native speed where it can be proven.** Integer variables the compiler can prove
  are `int64` become straight C loops; see [performance](docs/performance/README.md).
* **Automatic memory management.** A non-moving mark & sweep collector reclaims
  everything, including cycles.
* **Python-parity builtins**, each compiled to one direct C call; `eval`/`exec`/
  `compile` are rejected at compile time by design.
* **Editor support.** A VSCode extension with highlighting, completion, hover, live
  error squiggles and a Run button ([setup](docs/development/editor-extension.md)).

Things that differ from Python on purpose: `//` is a comment (no floor division);
`()` is the call operator and `in` tests membership; `and`/`or` return `bool`;
an unparenthesised `a, b` joins into
text; builtins are call-only; exception matching is by exact class. See
[gotchas](docs/guide/gotchas.md).

## Documentation

Everything is indexed in **[docs/README.md](docs/README.md)**. The essentials:

| | |
|---|---|
| [Install](INSTALL.md) | the Windows and Linux packages, building from source, the editor extension, updating |
| [Getting started](docs/guide/getting-started.md) | install, first program, where files go |
| [Language tour](docs/guide/language-tour.md) | the language, with executed examples |
| [Modules and imports](docs/guide/modules.md) | multi-file programs, selective loading, zero runtime cost |
| [Gotchas](docs/guide/gotchas.md) | what surprises Python programmers |
| [Errors and diagnostics](docs/guide/errors-and-diagnostics.md) | reading messages, exit codes |
| [CLI reference](docs/guide/cli.md) | `run`, `build`, `check`, the cache, background programs |
| [Builtins guide](docs/guide/builtins.md) | all 92 builtins, methods, files |
| [`SPEC.md`](SPEC.md) | the normative specification ([map by topic](docs/reference/spec-map.md)) |
| [Known issues](docs/reference/known-issues.md) | reproduced bugs with workarounds |
| [Architecture](docs/internals/architecture.md) | how the compiler and runtime fit together |
| [Building and testing](docs/development/building-and-testing.md) | tests, benchmarks, contributing |
| [Changelog](CHANGELOG.md) | what changed per version |

## CLI summary

| Command | Behaviour |
|---|---|
| `cstar <file>` / `cstar run <file> [args…]` | compile (content-hash cached) and execute |
| `cstar build <file> [-o out]` | emit a native executable (default `./<basename>`: the source name without its extension, in the current directory) |
| `cstar check <file>` | parse + semantic analysis only, including every imported declaration (strict); silent on success |
| `cstar --help`, `--version` | usage; prints `cstar 0.7.0` |

Source files end in `.cst` (the old `.pen`/`.pent` were removed in 0.7.0: rename them). Exit codes: `0` success, `1` compile/runtime
error, `2` usage error. Full reference: [CLI](docs/guide/cli.md).

## Repository layout

| Path | Contents |
|---|---|
| `src/` | the compiler: driver, lexer, parser, import linker (`modules.cpp`), semantic pass, C code generator, diagnostics |
| `runtime/` | the C11 runtime (`cstar_rt.{h,c}`) linked into every program |
| `tests/` | the harness (`run_tests.sh`), 387 cases in `tests/cases/`, and `check_docs.py` |
| `editors/vscode/` | the VSCode extension |
| `bench/` | benchmark runners, generated cases, C++ twins, recorded results |
| `tools/` | `embed.cpp`, which embeds the runtime into the compiler |
| `docs/` | all documentation ([index](docs/README.md)) |
| `build/` | build outputs created by `make` |

## Code signing policy

Free code signing provided by [SignPath.io](https://about.signpath.io),
certificate by [SignPath Foundation](https://signpath.org).

- **What is signed:** cstar's own Windows programs: `cstar.exe`, the setup's
  PATH helper `pathedit.exe`, and the setup program. The bundled
  [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) compiler is shipped as
  its project releases it.
- **How:** only GitHub Actions builds of this public repository are signed
  (`.github/workflows/ci.yml`, job `dist`). Release builds are signed only from
  a `v*` tag, after the maintainer approves the signing request.
- **Roles:** committers and reviewers, and approvers of release signing: the
  maintainer, [Lord-hiren](https://github.com/Lord-hiren).
- **Privacy:** cstar sends nothing over the network by itself. A cstar program
  connects only where it calls `http_get` or `http_post`.

Details, and what isn't signed: [code signing](docs/development/code-signing.md).

## Roadmap

0.7.0 brought the cross-platform SDK, native interop, the built-in HTTP server
with JSON and the package manager. Next are tensors with automatic GPU pickup
(v0.8), AI training (v0.9) and user-defined rules (v0.10).
Language work from the specification (§13) continues alongside: generators
(the rest of Stage 2D), static typing and a standard library (`net`, `web`,
`proc`, `parse`, …). See [history](docs/history/README.md).
