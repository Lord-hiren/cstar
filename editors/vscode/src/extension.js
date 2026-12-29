'use strict';

// cstar Language support for VSCode.
//
//  * Autocomplete: language keywords (M1 + Stage 2A control flow + Stage 2B
//    `global`/`nonlocal` + Stage 2C `try except finally raise as class is`),
//    builtins `print`/`range` (2A), the Stage 2B reserved call-only builtins
//    `len str int float bool type encode decode set` + the Stage 2C
//    `collect`, the 0.2.1 `input time clock` + the 0.2.1 Python-parity set
//    (43 entries `abs … zip` + nine always-fail stubs + the compile-time
//    rejected `eval exec compile` — SPEC §5.11), method names after a `.`
//    (the full 2B collection/Text/Bytes
//    method surface), the 0.2.1 cross-scope form `variable.<qualifier>`
//    (qualifier completions: `global`, `parent`, and every function declared
//    in the file — NOT the method list), and every identifier declared in
//    the open document (functions get the Function icon).
//  * Hover: the same docs on pointer-over — every builtin's signature
//    (placeholders stripped) + contract, keywords/constants, the twelve
//    builtin exception classes, method names right of a dot (per-type
//    contracts), the `variable.` qualifier form, and user function
//    (`name():` / `name(params):`) and class declarations (signature + line).
//  * Live diagnostics: debounced `cstar check` runs (parse + semantic
//    analysis only — code is never compiled or executed) whose
//    `file:line:col: error: msg` output is mapped to editor squiggles.
//  * `cstar.toggleLineComment` command: line-comment toggling for BOTH
//    `#` and `//` (the built-in Ctrl+/ can only use the one token declared
//    in language-configuration.json, which is `#`).
//  * `cstar.run` command + Run button (editor title ▶ and editor context
//    menu): runs THE FILE THE DEVELOPER IS ON — the clicked editor's
//    resource when the button passes one, else the active document — after
//    saving it, via `cstar run <file>` in a reusable "cstar" terminal
//    (interactive stdin, so input() works; the terminal is recreated if it
//    was closed in the meantime).
//
// No dependencies beyond the vscode API.

const vscode = require('vscode');
const os = require('os');
const fs = require('fs');
const path = require('path');
const { spawn } = require('child_process');
const { shellKind, runCommand } = require('./shell');
const cli = require('./cli');

/** @type {vscode.DiagnosticCollection} */
let diagCollection;
/** @type {vscode.OutputChannel} */
let outputChannel;
/** @type {Map<string, NodeJS.Timeout>} */
const pending = new Map();
let checkCounter = 0;
let cliWarned = false;

const RESERVED = new Set([
  // M1
  'main', 'return', 'True', 'False', 'None', 'print',
  // Stage 2A — 14 new reserved keywords
  'if', 'elif', 'else', 'for', 'while', 'break', 'continue',
  'switch', 'case', 'pass', 'and', 'or', 'not', 'in',
  // Stage 2A — new reserved builtin (call-only, like print)
  'range',
  // Stage 2B — 2 new reserved keywords (declaration forms)
  'global', 'nonlocal',
  // Stage 2B — 9 new reserved builtins (call-only, §8)
  'len', 'str', 'int', 'float', 'bool', 'type', 'encode', 'decode', 'set',
  // Stage 2C — 7 new reserved keywords (exceptions + classes/identity)
  'try', 'except', 'finally', 'raise', 'as', 'class', 'is',
  // Stage 2C — new reserved builtin (call-only, §5.11)
  'collect',
  // Post-2C basics (TODO.txt) — new reserved builtins (call-only)
  'input', 'time', 'clock', 'http_post', 'http_get', 'url_encode',
  // SIMD vector builtins (call-only, no named arguments; src/semantic.cpp)
  'fvec', 'ivec', 'fvec_fill', 'ivec_fill', 'dot',
  // 0.2.1 — Python-parity builtins (SPEC §5.11.3): 43 implemented entries
  'abs', 'all', 'any', 'ascii', 'bin', 'bytes', 'callable', 'chr',
  'delattr', 'dict', 'dir', 'divmod', 'enumerate', 'filter', 'format',
  'getattr', 'globals', 'hasattr', 'hash', 'hex', 'id', 'isinstance',
  'iter', 'list', 'locals', 'map', 'max', 'min', 'next', 'oct', 'open',
  'ord', 'pow', 'repr', 'reversed', 'round', 'setattr', 'slice', 'sorted',
  'sum', 'tuple', 'vars', 'zip',
  // 0.2.1 — nine always-fail stubs (SPEC §5.11.6)
  'breakpoint', 'classmethod', 'help', 'issubclass', 'memoryview',
  'object', 'property', 'staticmethod', 'super',
  // 0.2.1 — the compile-time-rejected dynamic-code trio (SPEC §5.11.6)
  'eval', 'exec', 'compile',
  // 0.4.0 — `args` and `env` are builtins but NOT reserved (SPEC §3.5,
  // §5.11.10): a user binding of the name wins, so they stay out of this set
  // (see SHADOWABLE_BUILTINS) and `*args` / `env = …` are ordinary names.
]);

// 0.4.0 — the shadowable builtins (SPEC §3.5, §5.11.10): documented in
// BUILTIN_DOCS, never reserved; hover shows the builtin only in call position.
// 0.5 adds `buffer`, `buffer_from` (SPEC §15.5) and `proc_open` (SPEC §15.6),
// and 0.6 `json_text`, `json_parse` (SPEC §5.11.11) and `tcp_connect`,
// `tcp_listen` (SPEC §5.11.12), and the event loop's `after`, `every`,
// `run_loop`, `stop_loop` (SPEC §5.11.13), shadowable the same way; and
// `http_app` (SPEC §5.11.14).
const SHADOWABLE_BUILTINS = new Set(['args', 'env', 'buffer', 'buffer_from', 'proc_open', 'json_text', 'json_parse', 'tcp_connect', 'tcp_listen', 'after', 'every', 'run_loop', 'stop_loop', 'http_app']);

const KEYWORD_DOCS = {
  'main': 'Special entry block — its body runs automatically when top-level execution reaches it:\n\n```cstar\nmain:\n    print("start"\n)```',
  'return': 'Return a value from a function. Bare `return` returns `None`. Falling off the end also returns `None`.',
  'True': 'bool literal',
  'False': 'bool literal',
  'None': 'The None value (the absence of a value).',
  'if': 'Conditional statement (`if cond:`) — also used mid-expression in ternaries (`a if cond else b`). Single-line bodies are allowed:\n\n```cstar\nif x > 0:\n    print(x\nif x > 0): print(x\n)```',
  'elif': 'Another condition in an `if` chain; conditions are tried in order, once each, until one is truthy:\n\n```cstar\nif x > 0:\n    print("pos"\nelif x == 0):\n    print("zero"\n)```',
  'else': 'Optional last branch of an `if` chain — runs only when no `if`/`elif` condition matched:\n\n```cstar\nif x > 0:\n    print("pos"\nelse):\n    print("not positive"\n)```',
  'for': 'Loop with a binding variable: `for var in iterable:` — requires an indented block. Iterates a `range(n)` value or a string:\n\n```cstar\nfor i in range(3):\n    print(i\n)```\nThe loop variable leaks after the loop.',
  'while': 'Pre-test loop — may run zero iterations. `break`/`continue` apply to the innermost loop:\n\n```cstar\nwhile x < 10:\n    x += 1\n```',
  'break': "Exit the innermost loop immediately. **Loop-only**: a compile error outside any loop (`'break' outside of a loop`); a `switch` does not count as a loop.",
  'continue': "Skip to the next iteration of the innermost loop. **Loop-only**: a compile error outside any loop (`'continue' outside of a loop`).",
  'switch': 'Multi-way branch; constant-literal labels only, first match wins (no fall-through, no `break` needed). `case *:` is optional and must be the last case:\n\n```cstar\nswitch v:\n    case 1:\n        print("one"\n    case *):\n        print("other"\n)```',
  'case': 'One arm of a `switch`. The label must be a constant literal (int/float/string/`True`/`False`/`None`); duplicate labels are a compile error. `case *:` is the wildcard arm and must come last.',
  'pass': 'No-op placeholder statement — use it where a block needs at least one statement:\n\n```cstar\nif ready:\n    pass\n```',
  'and': 'Logical AND. **Returns `Bool`** and short-circuits: if the left operand is falsy, the right side is never evaluated.',
  'or': 'Logical OR. **Returns `Bool`** and short-circuits: if the left operand is truthy, the result is `True` without evaluating the right side.',
  'not': 'Logical NOT. Returns `Bool`: `not a` is `!truthy(a)`; truthiness is total (never an error).',
  'global': 'Declaration form (Stage 2B): `global name` / `global a, b` — later assignments in the function target the module global.\n\n```cstar\ncount = 0\nbump():\n    global count\n    count += 1\n```\n\nMust appear **before any binding or use** of the name in the function (else `name \'x\' is used before \'global\' declaration`). Reading a global needs no declaration; mutating an object\'s contents (`xs.append(1)`) is not a rebinding and needs no declaration. At top level / in `main:` it is allowed but redundant.',
  'nonlocal': 'Declaration form (Stage 2B): `nonlocal name` / `nonlocal a, b` — assignments target the **nearest enclosing function\'s** binding (used from a nested function to rebind an enclosing local).\n\n```cstar\nouter():\n    n = 0\n    inner():\n        nonlocal n\n        n += 1\n```\n\nMust appear **before any binding or use** of the name; without it, assigning to an enclosing local from a nested function creates/shadows a local instead. No enclosing binding → `no binding for nonlocal \'n\' found`. Mutating contents needs no declaration.',
  'try': 'Exception handling (Stage 2C). Block-form body; one or more `except` clauses and/or a `finally` (at least one required):\n\n```cstar\ntry:\n    risky(\nexcept ValueError as e):\n    print(e\nfinally):\n    print("always"\n)```\n\n`break`/`continue`/`return` crossing a `finally` run it first.',
  'except': 'Catches the pending exception. Matching is **exact class identity** (no inheritance): `except TypeError:` does not catch a `ValueError`; bare `except:` catches everything. `as e` binds the exception instance for the clause body (`.type` / `.message` attributes). A non-class except expression at runtime → `TypeError: except expects a class, got <t>`.',
  'finally': 'Runs exactly once per entry path — normal completion, `break`/`continue`/`return` out of the `try`, and exception unwind. Optional trailing clause of a `try`; a second one is a compile error (`duplicate \'finally\' clause`).',
  'raise': 'Raise an exception (Stage 2C): `raise e` with an instance (re-raise via the `as` binding), or a bare builtin exception class (`raise ValueError` — constructs an instance with an empty message). Anything else → `TypeError: exceptions must be class or instance, got <t>`; user classes/instances are not raisable. There is no bare `raise`.',
  'as': 'Binds the caught exception in an `except … as e:` clause (Stage 2C) — the only place `as` appears. The binding is scoped like other statement bindings and lives for the clause body:\n\n```cstar\ntry:\n    parse(data\nexcept ValueError as e):\n    print(e\n)```',
  'class': 'Declare a class (Stage 2C) — **block form, top level or `main:` only**, body holds methods (and `pass`) only:\n\n```cstar\nclass Point:\n    __init__(self, x, y):\n        self.x = x\n        self.y = y\n\n    move(self, dx, dy):\n        self.x += dx\n        self.y += dy\n```\n\n`self` is an explicit first parameter. Fields are dynamic (`p.x = 1` reads/writes any attribute); `Point(1, 2)` runs `__init__`. No inheritance, no class attributes; the class name is an ordinary guarded global (reads before the declaration runs → `global variable \'Point\' used before assignment`).',
  'is': 'Object-identity operator (Stage 2C): `a is b` / `a is not b` at comparison precedence. True iff the same heap object (instances, lists, …), shared storage for text/bytes, or equal non-heap values (`1 is 1` → True, `1 is 1.0` → False, `None is None` → True). Never a runtime error; never constant-folded.',
  '->': 'Retired — `->` is **not an operator** in v0.3. It spelled the call in pre-0.3 releases (and, before that, the `for` binder), but calls are now written `f(args)`, zero-argument calls `f()`, and declarations `name(args):` or `name():`.\n\n```cstar\nprint("hi")\nf(x, y)\np.step(i)\n```\nThe parser rejects it with \'->\' is not an operator; call with \'f(args)\'`.',
  'in': 'Membership / loop-binding operator. Membership — usable in `if`/`while` headers and mid-expression, returning `Bool` (a string target tests byte-substring containment):\n\n```cstar\nif x in range(5):\n    print("in range"\n)```\n\nBinding form in a `for` header:\n\n```cstar\nfor item in collection:\n    print(item\n)```\n',
  'import': 'Module import (Stage 2D): `import m` / `import m as x`. `m` may be dotted (`import lib.toolkit`). Imports resolve relative to the importing file, then the current working directory, then the project\'s folder and the packages of its `cstar.toml`, then each `$CSTAR_PATH` entry — and are top-level only. Binding the last dotted component as the module name.\n\n```cstar\nimport lib.toolkit\nimport lib.toolkit as tk\n```',
  'from': 'Selective module import (Stage 2D): `from m import a` / `from m import a as b` / `from m import a, b as c`. Imported names bind exactly like local declarations. Top-level only.\n\n```cstar\nfrom lib.ports import probe\nfrom AI import jev\n```',
};

// ---------------------------------------------------------------------------
// 2C — the twelve builtin exception classes (SPEC §6.10). Catch with exact
// class identity (no inheritance); instances expose `.type` (class-name
// text) and `.message` (raw text). Hover-only table.
// ---------------------------------------------------------------------------

const EXCEPTION_DOCS = {
  'Exception': 'The generic class for a user `raise Exception("…")` — never raised by the runtime itself. Matching is **exact**: `except Exception:` catches only exceptions whose class is exactly `Exception` (not `TypeError`, not `ValueError`, …); use a bare `except:` to catch everything. Instances expose `.type` and `.message`.',
  'TypeError': 'Wrong **type** for the operation: `len(5)`, `int([])`, calling a missing method (`\'<t>\' object has no method \'<m>\'`), `setattr` on a non-instance, unhashable keys. Raised by the runtime and most builtins.',
  'ValueError': 'Right type, bad **value**: `int("x")` (`invalid literal for int(): …`), `chr()` out of range or a surrogate, `open(path, "x")`, `pow(a, b, mod)` with `mod ≤ 0`, `max()`/`min()` over an empty sequence.',
  'NameError': 'Reading a variable before it was assigned — the guard raises it (`global variable \'x\' used before assignment`, local form likewise), including a `variable.<qualifier>` target that was never assigned.',
  'ZeroDivisionError': 'Integer `/` or `%` by zero (`division by zero`); also `divmod(a, 0)`.',
  'IndexError': 'List/tuple index out of range (`list index out of range`); negative indices count from the end.',
  'KeyError': 'Missing map key — `m[k]` and `map.pop(k)` without a default (`map key not found`).',
  'AttributeError': 'Attribute read/delete that misses: `e.nope` on an exception, `p.missing` on an instance, `delattr` on a missing field, deleting a class method (`… belongs to its class and cannot be deleted`). `getattr`/`hasattr` with a default never raise it.',
  'RuntimeError': 'Internal fallbacks (out of memory inside error reporting, unknown-class default) plus the always-failing stubs (`super()`, `property()`, `object()`, …) raise it with the reason (SPEC §5.11.6); user `raise RuntimeError("…")` also constructs it. Matching is **exact** — `except RuntimeError:` catches only `RuntimeError`; a bare `except:` catches everything.',
  'StopIteration': 'Raised by `next(iterator)` at the end of iteration when no default is given; `for` loops absorb it internally.',
  'FileNotFoundError': '`open(path)` on a path that does not exist (mode `r`); the message names the path.',
  'OSError': 'A file used the wrong way — writing to a file opened without `w`/`a` (`file not open for writing`).',
};

// ---------------------------------------------------------------------------
// 0.2.1 — cross-scope variable access `variable.<qualifier> <name>`. A
// contextual 4-token atom (NOT a reserved keyword: `variable` remains a
// legal identifier) — docs/reference/cross-scope-access.md.
// ---------------------------------------------------------------------------

const VARQUAL_DOC =
  '`variable.<qualifier> <name>` — read/write a variable in another scope, ' +
  'no `global`/`nonlocal` declaration needed (contextual form — `variable` ' +
  'itself stays a legal identifier):\n\n' +
  '- `variable.global n` — the **module global** `n`, from anywhere\n' +
  "- `variable.parent n` — the **enclosing function's** binding, from a nested function\n" +
  '- `variable.<fn> n` — a **sibling (or self) function\'s** binding, when the\n' +
  '  named function shares this scope (top-level ↔ top-level, nested ↔ nested)\n\n' +
  '```cstar\ng = 0\n\ntick():\n    variable.global g += 1\n```\n\n' +
  'Full rules: `docs/reference/cross-scope-access.md`.';

const VARQUAL_QUALIFIER_DOCS = {
  'global': '`variable.global n` — read/write the **module global** `n` from ' +
    'wherever you are. No `global` declaration, and every `variable.global` ' +
    'site and the owner share one storage:\n\n```cstar\ng = 0\ntick():\n    variable.global g += 1\n```',
  'parent': "`variable.parent n` — read/write the **enclosing function's** " +
    'binding `n` from a nested function. No `nonlocal` declaration needed:\n\n' +
    '```cstar\nouter():\n    n = 0\n    inner():\n        variable.parent n += 1\n```',
};

// ---------------------------------------------------------------------------
// 0.5 — native interop declarations (SPEC §4.5, §15.3). Contextual like
// `variable`: `cfunc NAME(`, `cinclude "…"` and `extern "…"` at the start of a
// line are declarations; anywhere else the words are ordinary names (not
// RESERVED).
// ---------------------------------------------------------------------------

const NATIVE_DOCS = {
  'cfunc': '`cfunc NAME(param: ctype, …) -> ctype:` (0.7.0) — a **C function**: typed ' +
    'parameters and a body written in C, at the top level. The body is every ' +
    'following line that is blank or indented deeper than the `cfunc` line; ' +
    'it is compiled by clang as it is (cstar comments and strings do not apply). ' +
    'The function is an ordinary cstar function value: arguments are checked and ' +
    'converted at the call (`TypeError`/`ValueError` at the call line), the ' +
    'result is converted back; no `->` returns `None`.\n\n' +
    'C types now: `int`/`i64`, `i32`, `i16`, `i8`, `u64`/`usize`, `u32`, `u16`, ' +
    '`u8`, `float`/`f64`, `f32`, `bool`, `text` (a NUL-terminated copy, valid for ' +
    'the call; also a result), `bytes` (pointer plus a hidden `<name>_len`, not ' +
    'copied, read-only), `buffer` (pointer plus a hidden `<name>_len`, not copied; ' +
    'C writes it in place; not a result), `ptr` (an opaque C pointer; `NULL` is ' +
    '`None`), and `None` as a result.\n\n' +
    'The body can raise with `cstar_raise("ValueError", "message")` (unknown class: ' +
    '`RuntimeError`), at the line of the cstar call.\n\n' +
    '```cstar\ncinclude "<math.h>"\n\ncfunc hyp(a: float, b: float) -> float:\n' +
    '    return sqrt(a * a + b * b);\n\nprint(hyp(3, 4))   # 5.0\n```\n\n' +
    'C errors and warnings are reported at the `.cst` line; unbalanced `{` `}` in ' +
    'the body is a cstar compile error. SPEC §15.3.',
  'cinclude': '`cinclude "<header>"` (0.7.0) — `#include <header>` for the program\'s C ' +
    'function bodies, at the top level. Each header is included once, before any ' +
    'C body; `<stdint.h>`, `<stddef.h>`, `<stdbool.h>` and `<string.h>` always are. ' +
    'A local header, `cinclude "file.h"`, is found relative to the `.cst` file that ' +
    'names it; its contents, and the local headers it includes, are part of the ' +
    'run-cache key. SPEC §15.3.',
  'extern': '`extern "lib", …:` (0.7.0) — **functions in a shared library**, at the top ' +
    'level. Each indented line declares one: `NAME(param: ctype, …) -> ctype as ALIAS` ' +
    '(`-> ctype` and `as ALIAS` optional). The cstar name is the alias, else `NAME`; ' +
    'the C symbol is `NAME`. The C types are those of `cfunc`, but `bytes` and `buffer` ' +
    'are a single pointer each (pass the length yourself) and a pointer is `ptr`.\n\n' +
    'Library names: `"c"`/`"m"` are the C and math libraries; a `.so` string is tried ' +
    'only on Linux, a `.dll` only on Windows; a relative path with a folder part is ' +
    'resolved from the `.cst` file\'s folder; a bare `x` tries `libx.so`, `x.so` ' +
    '(Linux) or `x.dll`, `libx.dll` (Windows). The current folder is never searched.\n\n' +
    'The library loads at the first call, after the arguments are checked; a failure ' +
    'raises `OSError` and is retried at the next call. A declaration that does not ' +
    'match the C function, or a variadic function (`printf`), is undefined behaviour.\n\n' +
    '```cstar\nextern "m":\n    cos(x: float) -> float\n\nextern "c":\n' +
    '    abs(n: i32) -> i32 as c_abs\n\nprint(cos(0.0), c_abs(-7))   # 1.0 7\n```\n\n' +
    'SPEC §15.4.',
};

const NATIVE_DECL_RE = {
  'cfunc': /^\s*cfunc\s+[A-Za-z_][A-Za-z0-9_]*\s*\(/,
  'cinclude': /^\s*cinclude\s+"/,
  'extern': /^\s*extern\s+"/,
};

// ---------------------------------------------------------------------------
// Stage 2B — reserved call-only builtins (M2-2B §8). `print`/`range` keep
// their dedicated items below (2A behavior untouched).
// ---------------------------------------------------------------------------

const BUILTIN_DOCS = {
  'len': {
    sig: 'len(${1:value})',
    doc: '`len(x)` — length of **text** (code points), **bytes**, **list**, **map**, **set** or **tuple**. Anything else → `object of type \'<t>\' has no length()`.',
  },
  'str': {
    sig: 'str(${1:value})',
    doc: '`str(x)` — the display form of any value as **text** (bytes display as `b"..."`, collections as `[e1, e2]` / `{k: v}` / `{e}` / `(e1, e2)` / `()`; 2C: classes as `<class C>`, instances as `<C instance>`, bound methods as `<method \'m\' of C>`, exception instances as `C: message`).',
  },
  'int': {
    sig: 'int(${1:value})',
    doc: '`int(x)` — int from text (decimal parse; invalid → `invalid literal for int(): \'<s>\'`), float (truncates toward zero), bool (0/1), bytes (decimal parse); int passes through.',
  },
  'float': {
    sig: 'float(${1:value})',
    doc: '`float(x)` — float from text, int, bool or bytes. Invalid text → `invalid literal for float(): \'<s>\'`.',
  },
  'bool': {
    sig: 'bool(${1:value})',
    doc: '`bool(x)` — truthiness. Falsy: `False`, `None`, `0`, `0.0`, empty text/bytes/list/map/set/tuple/range; everything else is truthy — including classes, instances, bound methods and functions.',
  },
  'type': {
    sig: 'type(${1:value})',
    doc: '`type(x)` — the type name as text. The display names are: `none` `int` `float` `bool` `text` `bytes` `list` `map` `set` `tuple` `function` `range` `class` `method` — the Text type is displayed as text (2B renamed it from string). An **instance** (incl. an exception) reports its **class name** (`"Point"`, `"ValueError"`).',
  },
  'encode': {
    sig: 'encode(${1:text})',
    doc: '`encode(t)` — UTF-8 **bytes** from **text**. Wrong type → `encode() expects text, got <t>`.',
  },
  'decode': {
    sig: 'decode(${1:bytes})',
    doc: '`decode(b)` — **text** from **bytes** (validates UTF-8; invalid → `invalid UTF-8 in decode()`). Wrong type → `decode() expects bytes, got <t>`. Also available as the `bytes` method `.decode()`.',
  },
  'set': {
    sig: 'set(${1:iterable})',
    doc: '`set(iterable)` / `set()` — build a **set** from a list/tuple/text/bytes/... . `set()` is the only empty-set literal (`{}` is an empty **map**). Call-only and reserved, like `print`.',
  },
  'collect': {
    sig: 'collect()',
    doc: '`collect()` (Stage 2C) — force a full garbage collection and return the **number of blocks freed** (`int`, call-only and reserved). The only observability of the collector; programs must not depend on its value.',
  },
  'input': {
    sig: 'input(${1:prompt})',
    doc: '`input()` / `input(prompt)` — read one line from stdin as **text** without its trailing newline; `None` at end of input (blank line returns `""`). An optional prompt is printed first (str form, no newline, flushed). Call-only and reserved.',
  },
  'time': {
    sig: 'time()',
    doc: '`time()` — seconds since the Unix epoch as **float** (wall clock, Python `time.time()` shape). Call-only and reserved.',
  },
  'clock': {
    sig: 'clock()',
    doc: '`clock()` — **monotonic** seconds from an arbitrary origin as `float`; never goes backwards — use `(clock()) - t0` for elapsed time / loop timeouts. Call-only and reserved.',
  },
  'http_post': {
    sig: 'http_post(${1:url}, ${2:body})',
    doc: '`http_post(url, body)` / `http_post(url, body, headers)` — POST `body` (a JSON **text**) to `url`; the optional 3rd argument `headers` is a **text** of one `Name: value` header per line (blank lines skipped; `None` = defaults). Returns the response as **text** of the form `STATUS\\nBODY` (STATUS = numeric HTTP status, BODY = raw response body). A connection/TLS failure before any bytes returns status `0` with BODY = the error message of the HTTP library (worded by libcurl on Linux, WinHTTP on Windows). Default headers: `Content-Type: application/json` (suppressed when a caller header sets Content-Type), `Accept: application/json`, `User-Agent: jev-pipeline/1.0 (cstar)`. Call-only and reserved; backed by libcurl on Linux and WinHTTP on Windows (connection reuse, keep-alive, HTTP/2–3; redirects are not followed). Reference client library: `extras/AI.cst` (`from AI import jev`).',
  },
  'http_get': {
    sig: 'http_get(${1:url})',
    doc: '`http_get(url)` / `http_get(url, headers)` — GET `url`; the optional 2nd argument `headers` is a **text** of one `Name: value` header per line (blank lines skipped; `None` = defaults). Returns the response as **text** of the form `STATUS\\nBODY` (STATUS = numeric HTTP status, BODY = raw response body). A connection/TLS failure before any bytes returns status `0` with BODY = the error message of the HTTP library (worded by libcurl on Linux, WinHTTP on Windows). Default headers: `Accept: application/json`, `User-Agent: jev-pipeline/1.0 (cstar)`. Call-only and reserved; backed by libcurl on Linux and WinHTTP on Windows (connection reuse, keep-alive, HTTP/2–3; redirects are not followed).',
  },
  'args': {
    sig: 'args()',
    doc: '`args()` (0.7.0) — a new **list** of **text**: the arguments given after the program (`cstar run scan.cst 10.0.0.1 80` and the built `./scan 10.0.0.1 80` both give `["10.0.0.1", "80"]`). The program name is not included; option-like (`-x`, `--help`) and empty arguments pass through as they are; no arguments → `[]`. On Windows the arguments are read from the wide command line as UTF-8. **Shadowable, not reserved**: a parameter, variable, function or import named `args` (e.g. `*args`) wins; only a call with no such binding is the builtin (SPEC §3.5, §5.11.10).',
  },
  'env': {
    sig: 'env(${1:name})',
    doc: '`env(name)` / `env(name, default)` (0.7.0) — the environment variable `name` as **text**, or `default` (`None` when omitted) if it is not set; a variable set to the empty text returns `""`. An empty name or one containing `=` returns the default. Read-only. Non-text name → `TypeError: env() expects text name, got <t>`. Names are case-insensitive on Windows (`env("path")` finds `PATH`). **Shadowable, not reserved**: a binding named `env` wins; only a call with no such binding is the builtin (SPEC §3.5, §5.11.10).',
  },
  'buffer': {
    sig: 'buffer(${1:n})',
    doc: '`buffer(n)` (0.7.0) — a new **buffer** of `n` zero bytes: fixed-length, mutable raw memory for C and binary formats. `len(b)`, `b[i]` (an `int` 0–255), `b[i] = v`, `b[i:j]` (a new `bytes`), `bytes(b)`, `for v in b`, `x in b`; methods `read`/`write`, `read_T`/`write_T` for `u8 i8 u16 i16 u32 i32 u64 i64 f32 f64` (little-endian; `_be` for big-endian), and `ptr()`. The storage never moves; a `ptr` from `b.ptr()` does not keep it alive. Negative `n` → `ValueError: buffer() size must not be negative, got <n>`. Passed to a `cfunc`/`extern` `buffer` parameter without a copy. **Shadowable, not reserved**: a binding named `buffer` wins (SPEC §3.5, §15.5).',
  },
  'buffer_from': {
    sig: 'buffer_from(${1:data})',
    doc: '`buffer_from(x)` (0.7.0) — a new **buffer** holding a copy of `x`, a `bytes` or another buffer; anything else → `TypeError: buffer_from() argument must be bytes or buffer, got <t>`. **Shadowable, not reserved** (SPEC §3.5, §15.5).',
  },
  'proc_open': {
    sig: 'proc_open(${1:pid})',
    doc: '`proc_open(pid)` (0.7.0) — open **another process\'s memory** (or this program\'s own): a `process` with `read(address, n)` → `bytes`, `write(address, data)` (a `bytes` or buffer), `close()`, `pid` and `closed`. Every read or write is all-or-nothing. The OS decides who may open whom (Linux: the ptrace access check, Yama\'s `ptrace_scope`; Windows: `OpenProcess`). Errors: `OSError: no process with id <pid>`, `permission denied for process <pid>`, `cannot read <n> bytes at 0x<addr> in process <pid>`, `<method>() on a closed process`. **Shadowable, not reserved** (SPEC §3.5, §15.6).',
  },
  'json_text': {
    sig: 'json_text(${1:value})',
    doc: '`json_text(value[, indent])` (0.7.0) — **JSON text** for `None`, bools, `int`, `float`, `text`, `list`, `tuple` (an array) and `map` (an object, insertion order), byte for byte as Python\'s `json.dumps`: `", "` and `": "` on one line; with `indent` (spaces as an `int`, or a `text` per level) one item per line. Non-ASCII is escaped (`\\u00e9`); floats as Python\'s repr; `nan`/`inf` → `NaN`/`Infinity`. Map keys may be text, int, float, bool or None (written as strings). Errors: `TypeError: Object of type <t> is not JSON serializable`, `keys must be str, int, float, bool or None, not <t>`, `json_text() indent must be int, text or None, not <t>`; `ValueError: Circular reference detected`, `JSON nesting is deeper than 10000 levels`. No named arguments: `json_text(v, 2)`. **Shadowable, not reserved** (SPEC §3.5, §5.11.11).',
  },
  'json_parse': {
    sig: 'json_parse(${1:source})',
    doc: '`json_parse(source)` (0.7.0) — reads **JSON** from a `text` or UTF-8 `bytes` value, as Python\'s `json.loads`: an object → a new `map` (document order; a repeated key keeps its first position and the last value), an array → a `list`, a string → `text`, a number without fraction or exponent → `int`, any other → `float`, `true`/`false`/`null` → `True`/`False`/`None`; `NaN`/`Infinity` accepted. Bad input raises `ValueError` with Python\'s message and position, e.g. `Expecting \',\' delimiter: line 3 column 7 (char 25)`; also `integer out of range: <digits>` (64-bit ints), `invalid UTF-8 in JSON input at byte <n>`, `JSON nesting is deeper than 10000 levels`; `TypeError: json_parse() expects text or bytes, got <t>`. A lone `\\uD800` escape becomes U+FFFD. No named arguments. **Shadowable, not reserved** (SPEC §3.5, §5.11.11).',
  },
  'tcp_connect': {
    sig: 'tcp_connect(${1:host}, ${2:port})',
    doc: '`tcp_connect(host, port[, timeout])` (0.7.0) — open a **TCP connection**: a `socket` with `send(data)` (text as UTF-8, `bytes` or buffer; sends everything), `recv(n)` (1 to `n` bytes, `b""` when the other side has closed), `shutdown()`, `set_timeout(t)`, `close()`, and `closed`, `timeout`, `local_host`, `local_port`, `peer_host`, `peer_port`. `host` is a name or an IPv4/IPv6 address (every address it resolves to is tried in turn); `port` 1..65535; `timeout` in seconds (`None` = wait forever) bounds the connect and then every call. Calls block. Errors are `OSError` with the same text on every OS: `cannot resolve host \'<h>\'`, `cannot connect to 127.0.0.1:9: connection refused`, `recv() timed out`, `send() failed: connection reset by peer`, `<method>() on a closed socket`. No named arguments. **Shadowable, not reserved** (SPEC §3.5, §5.11.12).',
  },
  'tcp_listen': {
    sig: 'tcp_listen(${1:host}, ${2:port})',
    doc: '`tcp_listen(host, port[, backlog])` (0.7.0) — a **listening TCP socket**: a `listener` with `accept()` → a `socket` for the next connection, `set_timeout(t)` (bounds `accept`), `close()`, and `closed`, `timeout`, `host`, `port`. `host` `""` = every IPv4 address, `"::"` every IPv6 address (IPv6 only); port `0` lets the OS pick a free port, read back from `l.port`; `backlog` (default 128) is the queue of connections not yet accepted. Errors are `OSError`: `cannot listen on 127.0.0.1:8080: address already in use`, `accept() timed out`, `<method>() on a closed listener`. No named arguments. **Shadowable, not reserved** (SPEC §3.5, §5.11.12).',
  },
  'after': {
    sig: 'after(${1:seconds}, ${2:fn})',
    doc: '`after(seconds, fn)` (0.7.0) — **event loop**: call `fn()` once, `seconds` from now (int or float ≥ 0; `0` = at the next turn of `run_loop()`). Returns a `timer` with `cancel()`, `active`, `seconds`. Timers run in due order, ties in creation order; one made during a turn runs in a later turn. Errors: `TypeError: after() argument \'fn\' must be callable, got <t>`, `ValueError: after() seconds must not be negative, got <v>`. No named arguments. **Shadowable, not reserved** (SPEC §3.5, §5.11.13).',
  },
  'every': {
    sig: 'every(${1:seconds}, ${2:fn})',
    doc: '`every(seconds, fn)` (0.7.0) — **event loop**: call `fn()` every `seconds` (> 0) until `t.cancel()`; calls missed while the program was busy are skipped, not caught up. Returns a `timer` (`cancel()`, `active`, `seconds`). `ValueError: every() seconds must be a positive number, got <v>`. No named arguments. **Shadowable, not reserved** (SPEC §3.5, §5.11.13).',
  },
  'run_loop': {
    sig: 'run_loop()',
    doc: '`run_loop()` (0.7.0) — run the **event loop**: wait for sockets (`on_data`, `on_accept`, queued `write`) and timers (`after`, `every`) and call their callbacks, until nothing is watched and no timer is active, or until `stop_loop()`. Returns None. An exception a callback does not catch leaves `run_loop()`; everything stays watched, so it can be called again. Linux uses epoll, Windows WSAPoll. `RuntimeError: run_loop() is already running` from inside a callback. **Shadowable, not reserved** (SPEC §3.5, §5.11.13).',
  },
  'stop_loop': {
    sig: 'stop_loop()',
    doc: '`stop_loop()` (0.7.0) — make `run_loop()` return after the current callback; what is watched stays watched for the next `run_loop()`. Does nothing outside the loop. **Shadowable, not reserved** (SPEC §3.5, §5.11.13).',
  },
  'http_app': {
    sig: 'http_app()',
    doc: '`http_app()` (0.7.0) — an **HTTP/1.1 server** on the event loop. `app.route(method, pattern, fn)` adds a route (`/users/<id>`, `/files/<path:rest>`; first match wins); `app.static(prefix, folder)` serves a folder\'s files; `app.listen(host, port)` starts it (as `tcp_listen`); `run_loop()` serves; `app.close()` stops. The handler gets a `request` (`method`, `path`, `params`, `query`, `headers`, `body`, `text()`, `json()`) and returns text (HTML), bytes, a map or list (JSON), None (204), or `(body, status[, headers])`. Unknown path → 404, wrong method → 405, a handler error → 500 (printed on stderr; the server keeps running). Keep-alive, pipelining, automatic HEAD. No arguments. **Shadowable, not reserved** (SPEC §3.5, §5.11.14).',
  },
  'url_encode': {
    sig: 'url_encode(${1:text})',
    doc: '`url_encode(t)` — percent-encode **text** for a query string / form body: the unreserved characters `A-Z a-z 0-9 - _ . ~` stay literal, every other UTF-8 byte becomes `%XX` (uppercase hex). Wrong type → `TypeError: url_encode() expects text, got <t>`. Call-only and reserved.',
  },

  // SIMD vectors — fixed-length float64 (`fvec`) / int64 (`ivec`) lanes.
  // Elementwise `+ - * / %` with the scalar operators' semantics; equal
  // lengths required (`ValueError: fvec length mismatch`); fvec and ivec
  // never mix (`TypeError`). Call-only, no named arguments.
  'fvec': {
    sig: 'fvec(${1:iterable})',
    doc: '`fvec(iterable)` — a SIMD **fvec** of float64 lanes from any iterable of numbers (`bool` counts as `0.0`/`1.0`). A non-number element → `TypeError: fvec() elements must be numbers, got <t>`. Elementwise `+ - * / %`, indexing, `v[i] = x`, iteration, `len`, `sum`/`min`/`max`; unhashable; slicing is a `TypeError`. Call-only and reserved.',
  },
  'ivec': {
    sig: 'ivec(${1:iterable})',
    doc: '`ivec(iterable)` — a SIMD **ivec** of int64 lanes; elements must be `int`/`bool` (`ivec([1.0])` → `TypeError: ivec() elements must be ints, got float`). Integer arithmetic wraps like scalar ints. Call-only and reserved.',
  },
  'fvec_fill': {
    sig: 'fvec_fill(${1:n}, ${2:v})',
    doc: '`fvec_fill(n, v)` — an **fvec** of `n` copies of the numeric scalar `v` (`n` must be a non-negative `int`). Call-only and reserved.',
  },
  'ivec_fill': {
    sig: 'ivec_fill(${1:n}, ${2:v})',
    doc: '`ivec_fill(n, v)` — an **ivec** of `n` copies of the `int`/`bool` scalar `v`. Call-only and reserved.',
  },
  'dot': {
    sig: 'dot(${1:a}, ${2:b})',
    doc: '`dot(a, b)` — inner product as a scalar: `float` for two `fvec`, `int` (wrapping) for two `ivec`. A length or type mismatch raises before any lane is read. Float results may differ in the last bits from a plain loop (vector-lane order / fused multiply-add). Call-only and reserved.',
  },

  // -------------------------------------------------------------------------
  // 0.2.1 — Python-parity builtins (SPEC §5.11.3). Same call-only/reserved
  // treatment as the legacy set; arity and named arguments are compile-time
  // checked (SPEC §5.11.1). Error wordings match CPython except cstar's
  // type names (text/None/map/class) — the documented deviations live in
  // SPEC §5.11.5.
  // -------------------------------------------------------------------------
  'abs': {
    sig: 'abs(${1:value})',
    doc: '`abs(x)` — absolute value of an `int` or `float`. `abs(INT64_MIN)` wraps per §5.3 (documented).',
  },
  'all': {
    sig: 'all(${1:iterable})',
    doc: '`all(it)` — `True` unless some element is falsy; empty → `True`; short-circuits on the first falsy element.',
  },
  'any': {
    sig: 'any(${1:iterable})',
    doc: '`any(it)` — `True` if some element is truthy; empty → `False`; short-circuits on the first truthy element.',
  },
  'ascii': {
    sig: 'ascii(${1:value})',
    doc: '`ascii(x)` — like `repr(x)` but every non-ASCII code point is escaped: `\\xNN` (< 0x100), `\\uNNNN` (< 0x10000), else `\\UNNNNNNNN`.',
  },
  'bin': {
    sig: 'bin(${1:value})',
    doc: '`bin(n)` — `0b1010` text for an `int` (`-0b…` for negatives). Non-int → `TypeError` `\'<t>\' object cannot be interpreted as an integer`.',
  },
  'bytes': {
    sig: 'bytes(${1:source})',
    doc: '`bytes()` / `bytes(n)` / `bytes(iterable)` / `bytes(b)` / `bytes(text, encoding="utf-8")` — empty, `n` zero bytes (bool → 0/1), one byte per 0..255 element, a copy, or a UTF-8 encode (**encoding required** for text; UTF-8 only). CPython wordings: `negative count`, `bytes must be in range(0, 256)`, `string argument without an encoding`.',
  },
  'callable': {
    sig: 'callable(${1:value})',
    doc: '`callable(x)` — `True` for function values, bound methods and classes (incl. exception classes); `False` otherwise. Never raises.',
  },
  'chr': {
    sig: 'chr(${1:codepoint})',
    doc: '`chr(i)` — one-character text for code point 0..0x10FFFF. Out of range → `ValueError`; surrogates rejected (UTF-8 cannot hold them) → `ValueError`.',
  },
  'delattr': {
    sig: 'delattr(${1:obj}, ${2:name})',
    doc: '`delattr(obj, name)` — delete one **dynamic instance field**; returns `None`. Missing field or non-instance → `AttributeError`; a class method → `AttributeError` (`… belongs to its class and cannot be deleted`).',
  },
  'dict': {
    sig: 'dict(${1:source})',
    doc: '`dict()` / `dict(source)` / `dict(a=1, b=2)` — build a **map**. At most one positional source (a map, or an iterable of 2-item pairs / a `zip` list) plus **arbitrary named keys** — named arguments are pairs here, not slot names.',
  },
  'dir': {
    sig: 'dir(${1:obj})',
    doc: '`dir()` — **sorted** names of the program globals table (in every scope — Python lists the local scope in functions; documented deviation). `dir(instance)` — sorted field + method names. Anything else → `TypeError` `\'<t>\' object has no attributes`.',
  },
  'divmod': {
    sig: 'divmod(${1:a}, ${2:b})',
    doc: '`divmod(a, b)` — `(quotient, remainder)` using cstar\'s C99 truncating `/` and `%` (**not** Python\'s floor — documented deviation): `divmod(-7, 2)` → `(-3, -1)`. `b == 0` → `ZeroDivisionError`.',
  },
  'enumerate': {
    sig: 'enumerate(${1:iterable})',
    doc: '`enumerate(it)` / `enumerate(it, start)` — **eager list** of `(index, item)` tuples (a list, not Python\'s iterator — documented deviation; iterate the pairs: `for p in enumerate(xs):`). `start` must be an `int`.',
  },
  'filter': {
    sig: 'filter(${1:function}, ${2:iterable})',
    doc: '`filter(fn, it)` — eager list of elements whose item is truthy; `fn` may be `None` (keeps truthy, like Python). Non-callable → `TypeError` `filter() arg 1 must be callable or None`. Callbacks are named `function` declarations (cstar has no lambdas).',
  },
  'format': {
    sig: 'format(${1:value}, ${2:spec})',
    doc: '`format(v)` / `format(v, spec)` — the Python format mini-language: `[[fill]align][sign][#][0][width][,][.precision][type]` with types `d i u b o x X c e E f F g G % s r`. Grouping counts from the right, `=`-align pads after the sign, a typeless int formats as `d`.',
  },
  'getattr': {
    sig: 'getattr(${1:obj}, ${2:name})',
    doc: '`getattr(obj, name)` / `getattr(obj, name, default)` — exactly what `obj.name` reads (instance field/method, exception `.type`/`.message`, file `.closed`/`.name`, `ptr` `.address`, process `.pid`/`.closed`); with `default`, a miss returns it instead of raising `AttributeError`. `name` must be text.',
  },
  'globals': {
    sig: 'globals()',
    doc: '`globals()` — a **map** of the module globals (name → current value) snapshotted at the call site; unassigned names are skipped and top-level functions appear as values.',
  },
  'hasattr': {
    sig: 'hasattr(${1:obj}, ${2:name})',
    doc: '`hasattr(obj, name)` — `True` iff `getattr(obj, name)` without a default would not raise (one shared probe). Never raises on its own.',
  },
  'hash': {
    sig: 'hash(${1:value})',
    doc: '`hash(x)` — the runtime value hash as an `int` (§5.3 wrap). Unhashable (`list`/`map`/`set`, instances) → `TypeError` `unhashable type: \'<t>\'`.',
  },
  'hex': {
    sig: 'hex(${1:value})',
    doc: '`hex(n)` — `0x1f` text for an `int` (`-0x…` for negatives); same `TypeError` as `bin`.',
  },
  'id': {
    sig: 'id(${1:value})',
    doc: '`id(x)` — `int`: heap objects → their address with bit 63 set (disambiguating fold); `int`/`float`/`bool`/`None` → a deterministic value-tagged fold (`(id(1)) == (id(1))`, `(id(True)) != (id(1))`). Identical static text literals may share storage — and an id.',
  },
  'isinstance': {
    sig: 'isinstance(${1:value}, ${2:type})',
    doc: '`isinstance(x, t)` / `isinstance(x, (t1, t2))` — **exact** type match: no subclassing (`isinstance(True, int)` is `False`). `t` may be a bare builtin-type name (`int`, `text`, `type`, … — rewritten at compile time), a type-name string (`"int"` — a cstar extension Python rejects), an exception class, a user class, or a tuple of those. A shadowing parameter/local of that name wins.',
  },
  'iter': {
    sig: 'iter(${1:value})',
    doc: '`iter(x)` — boxed iterator: text/bytes by code point, list/tuple/set by element, map by key, range, file by line; `iter(iterator)` returns it unchanged (Python: `(iter(it)) is it`). Non-iterable → `TypeError` `\'<t>\' object is not iterable`.',
  },
  'list': {
    sig: 'list(${1:iterable})',
    doc: '`list(it)` / `list()` — eager **list** copy of any iterable; `list()` is `[]`.',
  },
  'locals': {
    sig: 'locals()',
    doc: '`locals()` — a **map** of the current frame: parameters + locals in declaration order (the globals table at top level); not-yet-assigned names are skipped.',
  },
  'map': {
    sig: 'map(${1:function}, ${2:iterable})',
    doc: '`map(fn, it, ...)` — eager list of `fn(...)` per index, stopping with the shortest input (like Python). `fn` is a named function declaration (`name(…):`; no lambdas).',
  },
  'max': {
    sig: 'max(${1:iterable})',
    doc: '`max(it)` / `max(a, b, ...)` / `max(..., key=fn, default=v)` — largest element. Empty without `default` → `ValueError` `max() arg is an empty sequence`; `key` must be callable or `None`.',
  },
  'min': {
    sig: 'min(${1:iterable})',
    doc: '`min(it)` / `min(a, b, ...)` / `min(..., key=fn, default=v)` — smallest element; mirror of `max` (`min() arg is an empty sequence`).',
  },
  'next': {
    sig: 'next(${1:iterator})',
    doc: '`next(it)` / `next(it, default)` — advance a boxed iterator one step; a **file** yields its next line including the trailing newline. Exhausted with `default` → `default`, without → `StopIteration`; non-iterator → `TypeError` `\'<t>\' object is not an iterator`.',
  },
  'oct': {
    sig: 'oct(${1:value})',
    doc: '`oct(n)` — `0o17` text for an `int` (`-0o…` for negatives); same `TypeError` as `bin`.',
  },
  'open': {
    sig: 'open(${1:path})',
    doc: '`open(path)` / `open(path, mode)` / `open(path, mode, encoding=…)` — a **file** value; modes `r`/`w`/`a` (+ optional `t`/`b`; `x` unsupported → `ValueError`), UTF-8 only. Missing file → `FileNotFoundError`. Methods: `read` `readline` `readlines` `write` `writelines` `seek` `tell` `flush` `close`; files iterate by line (`for line in f:`) and work with `next(f)`.',
  },
  'ord': {
    sig: 'ord(${1:char})',
    doc: '`ord(c)` — code-point `int` of a one-character text. Empty → `TypeError` `ord() expected a character, but string of length 0 found`; longer → `… of length <n> found`; non-text → `ord() expected string of length 1, but <t> found`.',
  },
  'pow': {
    sig: 'pow(${1:base}, ${2:exp})',
    doc: '`pow(a, b)` / `pow(a, b, mod)` — wrapping int power (§5.3) or `float`; the 3-arg form is int-only with an int modulus (`mod ≤ 0` → `ValueError`, negative exponent → `ValueError`) — `__int128` modular exponentiation.',
  },
  'repr': {
    sig: 'repr(${1:value})',
    doc: '`repr(x)` — the quoted/escaped form: text as a single-quoted string with the standard escapes (newline, tab, backslash, single quote — interior double quotes kept raw), collections quoting their inner text, bytes as `b"…"`; non-text → its display form.',
  },
  'reversed': {
    sig: 'reversed(${1:sequence})',
    doc: '`reversed(seq)` — **eager reversed list** of range/text/bytes/list/tuple/map (map → keys, like Python). Sets, iterators and anything else → `TypeError` `\'<t>\' object is not reversible`.',
  },
  'round': {
    sig: 'round(${1:value})',
    doc: '`round(x)` / `round(x, n)` — banker\'s half-even rounding. `int` + non-negative `n` → the value unchanged; `int` + negative `n` → rounded to that power of ten; `float` + `n` → `float`; no `n` → `int`.',
  },
  'setattr': {
    sig: 'setattr(${1:obj}, ${2:name}, ${3:value})',
    doc: '`setattr(obj, name, value)` — set a **dynamic instance field**; returns `None`. Non-instance → `TypeError` `cannot assign attribute \'<n>\' on \'<t>\'` — the same error as `obj.name = v` (documented deviation from Python\'s `AttributeError`).',
  },
  'slice': {
    sig: 'slice(${1:stop})',
    doc: '`slice(stop)` / `slice(start, stop)` / `slice(start, stop, step)` — returns the **`(start, stop, step)` tuple** (missing components → `None`); a single positional binds **stop** (`slice(5)` → `(None, 5, None)`). Inert value: `xs[slice_obj]` does not slice — use `xs[a:b]` (documented deviation).',
  },
  'sorted': {
    sig: 'sorted(${1:iterable})',
    doc: '`sorted(it)` / `sorted(it, key=fn, reverse=…)` — a new sorted **list**; stable merge sort. `key` callable or `None`; `reverse` is truth-tested (any truthy value reverses, like Python). Incomparable items → the `<` comparison `TypeError` (cstar orders only numbers/text — documented).',
  },
  'sum': {
    sig: 'sum(${1:iterable})',
    doc: '`sum(it)` / `sum(it, start)` — left fold with `+`: int/float arithmetic; a **text `start` concatenates** (`sum(["a","b"], "")` → `"ab"` — Python refuses; documented deviation).',
  },
  'tuple': {
    sig: 'tuple(${1:iterable})',
    doc: '`tuple(it)` / `tuple()` — eager **tuple** copy of any iterable; `tuple()` is `()`.',
  },
  'vars': {
    sig: 'vars(${1:obj})',
    doc: '`vars()` — like `locals()` (the frame map); `vars(instance)` — a map copy of its dynamic fields; anything else → `TypeError` `\'<t>\' object has no attributes`.',
  },
  'zip': {
    sig: 'zip(${1:iterables})',
    doc: '`zip(a, b, ...)` — **eager list** of tuples, one per index, stopping with the shortest input (a list, not Python\'s iterator — documented deviation); `zip()` is `[]`.',
  },

  // -------------------------------------------------------------------------
  // 0.2.1 — the nine always-failing stubs (SPEC §5.11.6): reserved, args
  // evaluate, then RuntimeError with the reason.
  // -------------------------------------------------------------------------
  'super': { sig: 'super()', doc: '`super()` — always raises `RuntimeError: super() is not supported: classes have no inheritance (SPEC §5.11.6)`.' },
  'property': { sig: 'property(${1:value})', doc: '`property(x)` — always raises `RuntimeError: property() is not supported: there are no descriptors or decorators`.' },
  'classmethod': { sig: 'classmethod(${1:fn})', doc: '`classmethod(f)` — always raises `RuntimeError: classmethod() is not supported: there are no decorators`.' },
  'staticmethod': { sig: 'staticmethod(${1:fn})', doc: '`staticmethod(f)` — always raises `RuntimeError: staticmethod() is not supported: there are no decorators`.' },
  'issubclass': { sig: 'issubclass(${1:cls}, ${2:class})', doc: '`issubclass(a, b)` — always raises `RuntimeError: issubclass() is not supported: classes have no inheritance`.' },
  'breakpoint': { sig: 'breakpoint()', doc: '`breakpoint()` — always raises `RuntimeError: breakpoint() is not supported: there is no interactive debugger`.' },
  'help': { sig: 'help()', doc: '`help()` — always raises `RuntimeError: help() is not supported: there is no interactive help (SPEC.md is the reference)`.' },
  'memoryview': { sig: 'memoryview(${1:bytes})', doc: '`memoryview(b)` — always raises `RuntimeError: memoryview() is not supported: bytes are immutable and have no buffer views`.' },
  'object': { sig: 'object()', doc: '`object()` — always raises `RuntimeError: object() is not supported: define your own class — every class is already a root`.' },

  // -------------------------------------------------------------------------
  // 0.2.1 — the dynamic-code trio: rejected at COMPILE time (SPEC §5.11.6).
  // -------------------------------------------------------------------------
  'eval': { sig: 'eval(${1:source})', doc: '`eval(source)` — **not available in cstar**: programs are compiled ahead of time and the runtime never compiles source. Calling it is a compile-time error (SPEC §5.11.6).' },
  'exec': { sig: 'exec(${1:source})', doc: '`exec(source)` — **not available in cstar**: calling it is a compile-time error — no embedded parser/interpreter in the runtime (SPEC §5.11.6).' },
  'compile': { sig: 'compile(${1:source})', doc: '`compile(source, filename, mode)` — **not available in cstar**: calling it is a compile-time error — the runtime never compiles source (SPEC §5.11.6).' },
};

// ---------------------------------------------------------------------------
// Stage 2B — method names after `.` (M2-2B §15; the runtime dispatch in
// runtime/cstar_rt.c is the source of truth). Only names the contract
// lists are here; user-class methods arrive in 2C.
// ---------------------------------------------------------------------------

const METHOD_DOCS = {
  // list
  'append': {
    types: 'list',
    doc: '`list.append(v)` — append one value to the end (mutates, returns None).',
  },
  'insert': {
    types: 'list',
    doc: '`list.insert(i, v)` — insert before index `i` (Python-style clamped; mutates, returns None).',
  },
  'index': {
    types: 'list',
    doc: '`list.index(v)` — index of the first element equal to `v`, else error `value not in list`.',
  },
  'reverse': {
    types: 'list',
    doc: '`list.reverse()` — reverse in place; returns None.',
  },
  'pop': {
    types: 'list, map, set',
    doc:
      '`list.pop()` / `list.pop(i)` / `list.pop(i, default)` — remove and return the last (or i-th, negative counts from the end) element; with a default, an out-of-range index returns it instead of erroring.\n\n' +
      '`map.pop(k)` / `map.pop(k, default)` — remove and return the value for `k` (missing without default → `map key not found`).\n\n' +
      '`set.pop()` — remove and return the first element in insertion order (empty set → `pop from an empty set`).',
  },
  'remove': {
    types: 'list, set',
    doc:
      '`list.remove(v)` — remove the first element equal to `v`, else error `value not in list`.\n\n' +
      '`set.remove(v)` — remove `v`, else error `value not in set`.',
  },
  'clear': {
    types: 'list, map, set',
    doc: '`clear()` — empty the collection in place; returns None. Works on list, map and set.',
  },
  // map
  'get': {
    types: 'map',
    doc: '`map.get(k)` / `map.get(k, default)` — value for key `k`; missing → `default`, or None when no default.',
  },
  'keys': {
    types: 'map',
    doc: '`map.keys()` — list of keys in insertion order (map iteration yields keys too).',
  },
  'values': {
    types: 'map',
    doc: '`map.values()` — list of values in insertion order.',
  },
  'items': {
    types: 'map',
    doc: '`map.items()` — list of `(key, value)` tuples in insertion order.',
  },
  // set
  'add': {
    types: 'set',
    doc: '`set.add(v)` — insert `v` (duplicates ignored); returns None.',
  },
  'discard': {
    types: 'set',
    doc: '`set.discard(v)` — remove `v` if present; never errors when absent.',
  },
  // text
  'upper': {
    types: 'text',
    doc: '`text.upper()` — uppercased copy (ASCII-only case mapping — documented 2B limitation).',
  },
  'lower': {
    types: 'text',
    doc: '`text.lower()` — lowercased copy (ASCII-only).',
  },
  'split': {
    types: 'text',
    doc: '`text.split(sep)` — split into a list of parts around a non-empty text `sep`.',
  },
  'join': {
    types: 'text',
    doc: '`sep.join(iterable)` — join text elements with the separator (called on the separator text).',
  },
  'find': {
    types: 'text',
    doc: '`text.find(sub)` — code-point index of the first occurrence of `sub`, or -1.',
  },
  'replace': {
    types: 'text',
    doc: '`text.replace(old, new)` — replace every occurrence of a non-empty `old` (returns a new text).',
  },
  'strip': {
    types: 'text',
    doc: '`text.strip()` — copy with leading/trailing ASCII whitespace removed.',
  },
  'starts_with': {
    types: 'text',
    doc: '`text.starts_with(p)` — Bool prefix test; `p` must be text.',
  },
  'ends_with': {
    types: 'text',
    doc: '`text.ends_with(p)` — Bool suffix test; `p` must be text.',
  },
  // bytes
  'decode': {
    types: 'bytes',
    doc: '`bytes.decode()` — no arguments; validating UTF-8 decode to text (same as the `decode()` builtin).',
  },
  // buffer (0.5, SPEC §15.5; read_T/write_T are added below) and process
  // (0.5, SPEC §15.6)
  'read': {
    types: 'buffer, process',
    doc: '`buffer.read(offset, n)` — a new `bytes` of the `n` bytes at `offset`. The range must lie inside the buffer, else `IndexError: read() offset <o> out of range for a buffer of length <n>`; negative `n` → `ValueError`.\n\n' +
      '`process.read(address, n)` — a new `bytes` of the `n` bytes at `address` in the process, all or nothing: `OSError: cannot read <n> bytes at 0x<addr> in process <pid>`; a closed process → `OSError: read() on a closed process`; a negative address or `n` → `ValueError`.',
  },
  'write': {
    types: 'buffer, process, socket',
    doc: '`buffer.write(offset, data)` — copy a `bytes` or buffer into the buffer at `offset` (the whole of it must fit, else `IndexError`); returns None.\n\n' +
      '`process.write(address, data)` — write a `bytes` or buffer at `address` in the process, all or nothing (`OSError: cannot write <n> bytes at 0x<addr> in process <pid>`; on Linux a read-only page is never written); returns None.\n\n' +
      '`socket.write(data)` (event loop, SPEC §5.11.13) — never waits: sends what the OS takes now (`text` as UTF-8, `bytes` or buffer) and queues the rest, which `run_loop()` sends; `s.pending` counts the queued bytes. Errors: `OSError: write() after end()`, `write() after shutdown()`, `write() failed: <reason>`.',
  },
  'close': {
    types: 'process, socket, listener, app',
    doc: '`process.close()` — release the process handle; calling it again does nothing. A read or write afterwards → `OSError: <method>() on a closed process`. The collector closes the handle of a process that is no longer reachable.\n\n' +
      '`socket.close()` / `listener.close()` — close the connection or stop listening; calling it again does nothing. Any other method afterwards → `OSError: <method>() on a closed socket` (or `listener`). The collector closes an unreachable one, but only when it runs.\n\n' +
      '`app.close()` — stop the HTTP server: idle connections close at once, busy ones after their response; calling it again does nothing (SPEC §5.11.14).',
  },
  // socket and listener (0.6, SPEC §5.11.12)
  'send': {
    types: 'socket',
    doc: '`socket.send(data)` — send every byte of `data` (a `text` as UTF-8, `bytes` or buffer), waiting while the OS buffers are full; returns None. Errors: `OSError: send() timed out` (the socket\'s timeout), `send() failed: connection reset by peer`, `send() after shutdown()`.',
  },
  'recv': {
    types: 'socket',
    doc: '`socket.recv(n)` — a new `bytes` of 1 to `n` bytes as soon as any arrive, or `b""` when the other side has closed or shut down its sending side. `n` ≥ 1 (`ValueError: recv() size must be positive, got <n>`). Errors: `OSError: recv() timed out`, `recv() failed: connection reset by peer`.',
  },
  'shutdown': {
    types: 'socket',
    doc: '`socket.shutdown()` — stop sending: the other side\'s `recv` then returns `b""`; receiving still works. Calling it again does nothing.',
  },
  'set_timeout': {
    types: 'socket, listener',
    doc: '`set_timeout(t)` — `None` (wait forever) or a number of seconds > 0 bounding each following `send`/`recv` (socket) or `accept` (listener); a call that runs out raises `OSError: <method>() timed out`. Read it back from `.timeout`.',
  },
  'accept': {
    types: 'listener',
    doc: '`listener.accept()` — wait for the next incoming connection and return its `socket` (which starts with no timeout). `OSError: accept() timed out` when the listener\'s timeout passes.',
  },
  // event loop (0.6, SPEC §5.11.13)
  'on_data': {
    types: 'socket',
    doc: '`socket.on_data(fn)` — watch the socket: `run_loop()` calls `fn(data)` with up to 64 KiB as it arrives, then once `fn(b"")` at the end of the stream, after which it no longer reads. `None` stops watching. While watched, `recv()` → `OSError: recv() on a socket watched by the loop`.',
  },
  'on_error': {
    types: 'socket',
    doc: '`socket.on_error(fn)` — `fn(exc)` with the `OSError` when the loop\'s reading or writing fails (`recv() failed: …`, `write() failed: …`); the socket is closed first. Without it `run_loop()` raises the error. `None` removes it.',
  },
  'on_accept': {
    types: 'listener',
    doc: '`listener.on_accept(fn)` — watch the listener: `run_loop()` accepts each new connection and calls `fn(socket)`. `None` stops watching. While watched, `accept()` → `OSError: accept() on a listener watched by the loop`.',
  },
  'end': {
    types: 'socket',
    doc: '`socket.end()` — close the socket once everything `write()` queued has been sent (at once when nothing is). Calling it again, or on a closed socket, does nothing.',
  },
  'route': {
    types: 'app',
    doc: '`app.route(method, pattern, fn)` — add an HTTP route: `fn(req)` answers `method` (letters, upper-cased) requests whose path matches `pattern`. `<name>` matches one segment (`req.params[name]`), `<path:name>` the rest of the path. Routes are tried in the order added; a GET route also answers HEAD. `ValueError: route() GET /x is already defined` (SPEC §5.11.14).',
  },
  'static': {
    types: 'app',
    doc: '`app.static(prefix, folder)` — serve the files of `folder` under the URL path `prefix` (GET and HEAD): `Content-Type` by extension, `index.html` for a folder, `Last-Modified` and `If-Modified-Since` → 304. Paths with `..` or `.`-led names, and files outside the folder, are 404; routes are tried first; the longest prefix wins. `ValueError: static() /assets is already mounted` (SPEC §5.11.14).',
  },
  'listen': {
    types: 'app',
    doc: '`app.listen(host, port[, backlog])` — start the HTTP server, with `tcp_listen`\'s rules (`port` 0 picks a free one; read it back from `app.port`); `run_loop()` then serves it. `OSError: listen() on an app that is already listening` (SPEC §5.11.14).',
  },
  'json': {
    types: 'request',
    doc: '`request.json()` — the request body parsed with `json_parse`; its `ValueError` when the body is not JSON (SPEC §5.11.14).',
  },
  'text': {
    types: 'request',
    doc: '`request.text()` — the request body decoded as UTF-8, invalid bytes replaced by U+FFFD (SPEC §5.11.14).',
  },
  'cancel': {
    types: 'timer',
    doc: '`timer.cancel()` — stop a timer from `after` or `every`; `t.active` becomes False. Calling it again does nothing.',
  },
  'ptr': {
    types: 'buffer',
    doc: '`buffer.ptr()` — the storage address as a `ptr` (never `None`, even for length 0). The storage never moves, but the `ptr` does not keep the buffer alive: keep a reference to the buffer while C uses the address.',
  },
};
// buffer typed access (SPEC §15.5): little-endian, `_be` for big-endian; any
// offset (no alignment), the whole value inside the buffer.
for (const t of ['u8', 'i8', 'u16', 'i16', 'u32', 'i32', 'u64', 'i64', 'f32', 'f64']) {
  for (const be of t.endsWith('8') ? [''] : ['', '_be']) {
    const order = be ? 'big-endian' : 'little-endian';
    const kind = t[0] === 'f' ? 'float' : 'int';
    METHOD_DOCS['read_' + t + be] = {
      types: 'buffer',
      doc: '`buffer.read_' + t + be + '(offset)` — the ' + order + ' `' + t + '` at `offset`, as ' +
        (kind === 'float' ? 'a `float`' : 'an `int`') +
        (t === 'u64' ? ' (above 2⁶³−1 → `ValueError`; `read_i64' + be + '` gives the bit pattern)' : '') + '.',
    };
    METHOD_DOCS['write_' + t + be] = {
      types: 'buffer',
      doc: '`buffer.write_' + t + be + '(offset, value)` — store `value` as a ' + order + ' `' + t + '` at `offset`' +
        (kind === 'float' ? ' (an `int` or a `float`' + (t === 'f32' ? ', rounded to the nearest f32' : '') + ')'
                          : ' (out of range → `ValueError: write_' + t + be + '() value <v> out of range for ' + t + '`)') +
        '; returns None.',
    };
  }
}

// True when the cursor sits on a method access `value.<word>` — the value may
// be a name, a call result `(f()).` or an index `xs[0].`; a digit before the
// dot that is NOT part of an identifier means a float literal (`x = 1.`), not
// a method access.
function isMethodAccess(linePrefix) {
  const m = /\.\s*([A-Za-z0-9_]*)$/.exec(linePrefix);
  if (!m) return false;
  if (/^[0-9]+$/.test(m[1])) return false; // typing the fractional part of a float
  const before = linePrefix.charAt(m.index - 1);
  if (!/[A-Za-z0-9_)\]]/.test(before)) return false;
  if (/[0-9]/.test(before)) {
    // Digit before the dot: identifier tail (`x1.`) is fine, a bare number
    // (`1.` while typing a float) is not.
    let i = m.index - 1;
    while (i >= 0 && /[0-9]/.test(linePrefix.charAt(i))) i--;
    if (!/[A-Za-z_]/.test(linePrefix.charAt(i))) return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// Run (TODO.txt: working Run button)
// ---------------------------------------------------------------------------

// Lazily created and reused across runs so history and scrollback live in
// one place; recreated after the user closes it (see onDidCloseTerminal in
// activate()). A real terminal (not a pipe) keeps stdin interactive, so
// input() prompts are answerable.
let runTerminal;

function ensureRunTerminal() {
  if (!runTerminal) runTerminal = vscode.window.createTerminal('cstar');
  return runTerminal;
}

// Settings live under `cstar.*` (the pre-rename Pentest keys were removed in
// cstar 0.4).
function setting(key, def, scope) {
  return vscode.workspace.getConfiguration('cstar', scope).get(key, def);
}

// The configured CLI name (default `cstar`).
function cliNames() {
  return [(setting('executable', 'cstar') || 'cstar').trim()];
}

// Where a bare CLI name is looked for (src/cli.js): PATH, then per OS —
// ~/.local/bin and the developer checkout on Linux; the folder the Windows
// setup recorded and its default folder on Windows.
function cliLocations(name) {
  return cli.cliLocations(name);
}

function resolveRunCli() {
  const names = cliNames();
  if (cli.isExplicitPath(names[0])) return names[0]; // explicit path — run as-is
  for (const name of names) {
    for (const loc of cliLocations(name).slice(1)) {
      if (fs.existsSync(loc)) return loc;
    }
  }
  return names[0]; // last resort: whatever the terminal's PATH finds
}

// The Run command for a terminal running `shellPath` (src/shell.js): `& '…'
// run '…'` in PowerShell, `"…" run "…"` in cmd, POSIX quoting in bash & co.
function runCommandFor(shellPath, platform, cliPath, file) {
  return runCommand(shellKind(shellPath, platform), cliPath, file);
}

// The shell VS Code starts new terminals with (the cstar terminal included).
function runShell() {
  return (vscode.env && vscode.env.shell) || '';
}

// Runs THE FILE THE DEVELOPER IS ON: the resource the ▶ button / context
// menu was clicked for (VSCode passes it as the first argument) — falling
// back to the active editor for palette/keybinding invocations. Dirty
// documents are saved first, so the terminal never runs stale code.
async function runActiveFile(resource) {
  let doc;
  if (resource && typeof resource.fsPath === 'string') {
    doc = vscode.workspace.textDocuments.find(
      (d) => d.uri && d.uri.toString() === resource.toString()
    );
    if (!doc && typeof vscode.workspace.openTextDocument === 'function') {
      try {
        doc = await vscode.workspace.openTextDocument(resource);
      } catch (e) {
        doc = undefined;
      }
    }
  }
  if (!doc) {
    const editor = vscode.window.activeTextEditor;
    doc = editor && editor.document;
  }
  if (!doc) {
    vscode.window.showInformationMessage('cstar: open a .cst file to run.');
    return;
  }
  if (doc.languageId !== 'cstar') {
    vscode.window.showInformationMessage(
      'cstar: Run File works on .cst documents.'
    );
    return;
  }
  if (doc.isUntitled) {
    vscode.window.showWarningMessage('cstar: save the file before running.');
    return;
  }
  if (doc.isDirty) {
    let saved = false;
    try {
      saved = await doc.save();
    } catch (e) {
      saved = false;
    }
    if (!saved) {
      vscode.window.showErrorMessage(
        'cstar: could not save the file — run cancelled.'
      );
      return;
    }
  }
  const command = runCommandFor(runShell(), process.platform, resolveRunCli(),
    doc.uri.fsPath);
  let term = ensureRunTerminal();
  try {
    term.show();
    term.sendText(command);
  } catch (e) {
    // The terminal was closed/disposed after all — recreate it so the Run
    // button keeps working for the file being developed.
    runTerminal = undefined;
    term = ensureRunTerminal();
    term.show();
    term.sendText(command);
  }
}

// ---------------------------------------------------------------------------
// Activation
// ---------------------------------------------------------------------------

function activate(context) {
  outputChannel = vscode.window.createOutputChannel('cstar');
  diagCollection = vscode.languages.createDiagnosticCollection('cstar');
  context.subscriptions.push(outputChannel, diagCollection);

  context.subscriptions.push(
    vscode.languages.registerCompletionItemProvider(
      { language: 'cstar' },
      { provideCompletionItems },
      '.' // Stage 2B: pop method completions right after `value.`
    )
  );

  // Hover: the same doc tables on pointer-over — builtins (signature +
  // contract), keywords/constants, the twelve exception classes, method
  // names right of a dot, the `variable.` qualifier form, and user
  // function (`name():` / `name(params):`) and class declarations
  // (signature + declaration line).
  context.subscriptions.push(
    vscode.languages.registerHoverProvider(
      { language: 'cstar' },
      { provideHover }
    )
  );

  context.subscriptions.push(
    vscode.commands.registerCommand('cstar.toggleLineComment', toggleLineComment)
  );
  context.subscriptions.push(
    vscode.commands.registerCommand('cstar.run', runActiveFile)
  );

  // A closed "cstar" terminal must not leave a dangling handle behind —
  // the next Run click then recreates it (ensureRunTerminal + the sendText
  // fallback in runActiveFile).
  context.subscriptions.push(
    vscode.window.onDidCloseTerminal((t) => {
      if (t === runTerminal) runTerminal = undefined;
    })
  );

  context.subscriptions.push(
    vscode.workspace.onDidChangeTextDocument((e) => schedule(e.document))
  );
  context.subscriptions.push(
    vscode.workspace.onDidOpenTextDocument((d) => schedule(d))
  );
  context.subscriptions.push(
    vscode.workspace.onDidSaveTextDocument((d) => schedule(d, 0))
  );
  context.subscriptions.push(
    vscode.workspace.onDidCloseTextDocument((d) => {
      clearPending(d);
      diagCollection.delete(d.uri);
    })
  );

  for (const doc of vscode.workspace.textDocuments) schedule(doc, 0);
}

function deactivate() {
  for (const t of pending.values()) clearTimeout(t);
  pending.clear();
  if (runTerminal) {
    runTerminal.dispose();
    runTerminal = undefined;
  }
}

// ---------------------------------------------------------------------------
// Autocomplete
// ---------------------------------------------------------------------------

function provideCompletionItems(document, position) {
  try {
    return buildCompletions(document, position);
  } catch (err) {
    outputChannel.appendLine(`completion provider error: ${err && err.message}`);
    return [];
  }
}

// v0.3 declarations have no `function` keyword: a function header is
// `name():` or `name(params):`. Scan line-by-line (the extension has no
// parser) and mark headers inside a class body as methods. Blank/comment
// lines do not close a class body; a dedent to the class's indent does.
const DECL_KEYWORDS =
  'if|elif|else|for|while|switch|case|try|except|finally|class|main|' +
  'return|pass|break|continue|raise|global|nonlocal|and|or|not|is|in|as';

function functionDeclarations(text) {
  const out = [];
  const lines = text.split('\n');
  const fnRe = new RegExp(
    '^(\\s*)(?!(?:' + DECL_KEYWORDS + ')\\b)' +
    '([A-Za-z_][A-Za-z0-9_]*)(\\s*(\\s*.*?))?\\s*:' +
    '(?:\\s*(?:#.*|//.*)?)?$'
  );
  const clsRe = /^(\s*)class\s+([A-Za-z_][A-Za-z0-9_]*)\s*:/;
  // SPEC §15.3: a cfunc header declares a function; its C body (blank or
  // deeper-indented lines) is not cstar and declares nothing.
  const cfnRe = /^(\s*)cfunc\s+([A-Za-z_][A-Za-z0-9_]*)\s*(\(.*?)\s*:\s*(?:(?:#|\/\/).*)?$/;
  // SPEC §15.4: an `extern "lib", …:` header is not a function named
  // `extern`; each deeper-indented line in its block declares a native
  // function, named by its alias (`as ALIAS`) or else its C name.
  const extRe = /^(\s*)extern\s+"/;
  const extDeclRe = /^\s*([A-Za-z_][A-Za-z0-9_]*)\s*\(.*?\)\s*(?:->\s*[A-Za-z_][A-Za-z0-9_]*\s*)?(?:as\s+([A-Za-z_][A-Za-z0-9_]*)\s*)?(?:(?:#|\/\/).*)?$/;
  let classIndent = -1;
  let cfuncIndent = -1;
  let externIndent = -1;
  for (let i = 0; i < lines.length; i++) {
    const line = lines[i];
    if (/^\s*$/.test(line)) continue;
    const indent = (/^\s*/.exec(line) || [''])[0].length;
    if (cfuncIndent >= 0) {
      if (indent > cfuncIndent) continue;  // still inside the C body
      cfuncIndent = -1;
    }
    if (/^\s*(?:#|\/\/)/.test(line)) continue;
    if (externIndent >= 0) {
      if (indent > externIndent) {
        const xd = extDeclRe.exec(line);
        if (xd) {
          out.push({
            name: xd[2] || xd[1],
            kind: 'function',
            native: true,
            sig: line.trim().replace(/\s*(?:#|\/\/).*$/, ''),
            line: i,
          });
        }
        continue;
      }
      externIndent = -1;
    }
    const xm = extRe.exec(line);
    if (xm) {
      externIndent = xm[1].length;
      continue;
    }
    const nm = cfnRe.exec(line);
    if (nm) {
      cfuncIndent = nm[1].length;
      out.push({
        name: nm[2],
        kind: 'function',
        native: true,
        sig: 'cfunc ' + nm[2] + nm[3] + ':',
        line: i,
      });
      continue;
    }
    const cm = clsRe.exec(line);
    if (cm) {
      classIndent = cm[1].length;
      out.push({
        name: cm[2],
        kind: 'class',
        sig: 'class ' + cm[2] + ':',
        line: i,
      });
      continue;
    }
    if (classIndent >= 0 && indent <= classIndent) classIndent = -1;
    const fm = fnRe.exec(line);
    if (fm) {
      out.push({
        name: fm[2],
        kind: classIndent >= 0 && indent > classIndent ? 'method' : 'function',
        sig: fm[2] + (fm[3] || '') + ':',
        line: i,
      });
    }
  }
  return out;
}

// Discover class methods from real source so after-`.` completion is derived,
// not hardcoded. Sources: classes declared in the current file, and classes
// in module files it imports (`import m` / `from m import …`).
function scanClasses(text) {
  const classes = {};
  const lines = text.split('\n');
  const clsRe = /^(\s*)class\s+([A-Za-z_][A-Za-z0-9_]*)\s*:/;
  const methRe = /^\s*([A-Za-z_][A-Za-z0-9_]*)\s*\([^)]*\)\s*:/;
  let cur = null;
  let classIndent = -1;
  for (let i = 0; i < lines.length; i++) {
    const line = lines[i];
    if (/^\s*(?:#|\/\/)/.test(line) || /^\s*$/.test(line)) continue;
    const cm = clsRe.exec(line);
    if (cm) {
      cur = cm[2];
      classIndent = cm[1].length;
      classes[cur] = classes[cur] || [];
      continue;
    }
    if (cur !== null && classIndent >= 0) {
      const indent = (/^\s*/.exec(line) || [''])[0].length;
      if (indent <= classIndent) {
        cur = null;
        classIndent = -1;
        continue;
      }
      const mm = methRe.exec(line);
      if (mm && !classes[cur].includes(mm[1])) classes[cur].push(mm[1]);
    }
  }
  return classes;
}

function importLines(text) {
  const out = [];
  const fromRe = /^\s*from\s+([A-Za-z0-9_.]+)\s+import\s+(.+)$/gm;
  let m;
  while ((m = fromRe.exec(text)) !== null) out.push({ module: m[1] });
  const importRe = /^\s*import\s+([A-Za-z0-9_.]+)(?:\s+as\s+[A-Za-z0-9_]+)?\s*$/gm;
  while ((m = importRe.exec(text)) !== null) out.push({ module: m[1] });
  return out;
}

// SPEC §16: `cstar.toml` as far as the editor needs it — the package's own name
// the folders of its `path` dependencies and the names of those from git. The compiler reports mistakes;
// here a line that is not understood is skipped.
function readManifest(dir) {
  const m = { dir, name: null, deps: {}, git: [] };
  const text = fs.readFileSync(path.join(dir, 'cstar.toml'), 'utf8').replace(/^\uFEFF/, '');
  const textRe = `"((?:[^"\\\\]|\\\\.)*)"|'([^']*)'`;
  const value = (r) => (r[2] !== undefined ? r[2] : r[1].replace(/\\(["\\])/g, '$1'));
  let section = '';
  for (const line of text.split(/\r?\n/)) {
    let r = /^\s*\[\s*([A-Za-z0-9_.-]+)\s*\]/.exec(line);
    if (r) {
      section = r[1];
      continue;
    }
    if (section === 'package') {
      r = new RegExp(`^\\s*name\\s*=\\s*(?:${textRe})`).exec(line);
      if (r) m.name = value(r);
    } else if (section === 'dependencies') {
      const key = /^\s*([a-z][a-z0-9_]*)\s*=\s*\{/.exec(line);
      r = new RegExp(`[{,]\\s*path\\s*=\\s*(?:${textRe})`).exec(line);
      if (key && r) m.deps[key[1]] = path.resolve(dir, value(r));
      else if (key && /[{,]\s*git\s*=/.test(line)) m.git.push(key[1]);
    }
  }
  return m;
}

// The manifest of the nearest cstar.toml in `dir` or above it, or null.
function findManifest(dir) {
  for (let d = path.resolve(dir); ; d = path.dirname(d)) {
    try {
      if (fs.statSync(path.join(d, 'cstar.toml')).isFile()) return readManifest(d);
    } catch (e) {
      /* none here */
    }
    if (path.dirname(d) === d) return null;
  }
}

// SPEC §16.6, §16.7: the folder of an installed package from git, by the commit
// in the project's cstar.lock; null when there is none.
function installedPackage(projectDir, name) {
  let text;
  try {
    text = fs.readFileSync(path.join(projectDir, 'cstar.lock'), 'utf8');
  } catch (e) {
    return null;
  }
  const entry = text.split('[[package]]').find((t) => t.includes(`\nname = "${name}"`));
  const commit = entry && /^commit = "([0-9a-f]+)"/m.exec(entry);
  const base = process.env.XDG_CACHE_HOME ||
    (process.platform === 'win32' ? process.env.LOCALAPPDATA : path.join(os.homedir(), '.cache'));
  return commit && base ? path.join(base, 'cstar', 'packages', name, commit[1]) : null;
}

// The file of a module imported by a file in docDir, in the order of SPEC
// §14.2 and §16.4. The check runs in the document's folder, so that is the
// current folder as well.
function resolveModule(spec, docDir) {
  const parts = spec.split('.');
  const candidates = [];
  const add = (dir, rel) => {
    if (rel.length > 0) candidates.push(path.join(dir, ...rel) + '.cst');
    candidates.push(path.join(dir, ...rel, '__init__.cst'));
  };
  add(docDir, parts);
  const m = findManifest(docDir);
  if (m) {
    add(m.dir, parts);
    if (m.name === parts[0]) add(m.dir, parts.slice(1));
    if (Object.prototype.hasOwnProperty.call(m.deps, parts[0])) {
      add(m.deps[parts[0]], parts.slice(1));
    }
    if (m.git.includes(parts[0])) {
      const dir = installedPackage(m.dir, parts[0]);
      if (dir) add(dir, parts.slice(1));
    }
  }
  for (const d of String(process.env.CSTAR_PATH || '').split(path.delimiter)) {
    if (d) add(d, parts);
  }
  for (const p of candidates) {
    try {
      if (fs.existsSync(p)) return p;
    } catch (e) {
      /* ignore unreadable/unsafe path */
    }
  }
  return null;
}

function buildCompletions(document, position) {
  const items = [];

  // Replace-range: the word being typed (fall back to an empty range at the
  // cursor if not on a word).
  const wordRange = document.getWordRangeAtPosition(position) ||
    new vscode.Range(position, position);
  const applyRange = (item) => { item.range = wordRange; };

  // Stage 2B: after `value.` offer ONLY method names (the receiver's static
  // type is unknown here, so the full per-type surface is listed; `detail`
  // says which types own the name).
  const lineText = document.lineAt(position.line).text.slice(0, position.character);

  // 0.2.1: after `variable.` offer the QUALIFIER surface (global / parent /
  // sibling function names) — not the method list: `variable.` is the
  // cross-scope atom, not a receiver (docs/reference/cross-scope-access.md §3).
  const vqM = /(?:^|[^\w.])variable\.([A-Za-z0-9_]*)$/.exec(lineText);
  if (vqM) {
    const qualifierItem = (label, detail, doc, kind, sort) => {
      const it = new vscode.CompletionItem(label, kind);
      it.detail = detail;
      it.documentation = new vscode.MarkdownString(doc);
      it.sortText = sort;
      applyRange(it);
      items.push(it);
    };
    qualifierItem('global', 'variable.global n — module global',
      VARQUAL_QUALIFIER_DOCS.global, vscode.CompletionItemKind.Keyword, '0_q_global');
    qualifierItem('parent', 'variable.parent n — enclosing function binding',
      VARQUAL_QUALIFIER_DOCS.parent, vscode.CompletionItemKind.Keyword, '0_q_parent');
    const qseen = new Set();
    for (const decl of functionDeclarations(document.getText())) {
      if (decl.kind !== 'function') continue; // class methods are not qualifiers
      if (decl.native) continue; // a C function has no cstar bindings
      const fn = decl.name;
      if (fn === 'global' || fn === 'parent' || qseen.has(fn)) continue;
      qseen.add(fn);
      qualifierItem(fn, `variable.${fn} n — binding of function ${fn}`,
        `\`variable.${fn} n\` — read/write the binding of the sibling (or self) ` +
        `function \`${fn}\`. \`${fn}\` must **share this scope** — top-level ↔ ` +
        'top-level, nested ↔ nested — and naming an enclosing function by name ' +
        'redirects to `variable.parent`. The compiler reports ' +
        '`\'<fn>\' is not a function sharing this scope` otherwise.',
        vscode.CompletionItemKind.Function, '1_q_' + fn);
    }
    return items;
  }

  if (isMethodAccess(lineText)) {
    for (const name of Object.keys(METHOD_DOCS)) {
      const spec = METHOD_DOCS[name];
      const item = new vscode.CompletionItem(name, vscode.CompletionItemKind.Method);
      item.detail = `method — ${spec.types}`;
      item.documentation = new vscode.MarkdownString(spec.doc);
      item.sortText = '0_m_' + name;
      applyRange(item);
      items.push(item);
    }

    // Derived methods (no hardcoding): classes declared in this file, plus
    // classes in the module files it imports (`import m` / `from m import …`).
    const docDir = path.dirname(document.uri.fsPath);
    const allClasses = scanClasses(document.getText());
    for (const im of importLines(document.getText())) {
      const modPath = resolveModule(im.module, docDir);
      if (!modPath) continue;
      let childText = '';
      try {
        childText = fs.readFileSync(modPath, 'utf8');
      } catch (e) {
        continue;
      }
      const childClasses = scanClasses(childText);
      for (const cn of Object.keys(childClasses)) {
        const base = allClasses[cn] || [];
        for (const methodName of childClasses[cn]) {
          if (!base.includes(methodName)) base.push(methodName);
        }
        allClasses[cn] = base;
      }
    }
    const seen = new Set();
    for (const cn of Object.keys(allClasses)) {
      for (const methodName of allClasses[cn]) {
        if (methodName.startsWith('_')) continue; // internal/dunder
        if (seen.has(methodName)) continue;
        seen.add(methodName);
        const item = new vscode.CompletionItem(methodName, vscode.CompletionItemKind.Method);
        item.detail = `method — ${cn}`;
        item.documentation = new vscode.MarkdownString(
          `\`${cn}.${methodName}(…)\` — a method of the \`${cn}\` class, derived from source.`
        );
        item.sortText = '0_c_' + cn + '_' + methodName;
        applyRange(item);
        items.push(item);
      }
    }
    return items;
  }

  for (const kw of Object.keys(KEYWORD_DOCS)) {
    const item = new vscode.CompletionItem(kw, vscode.CompletionItemKind.Keyword);
    item.detail = /^[A-Za-z_]/.test(kw) ? 'cstar keyword' : 'cstar operator';
    item.documentation = new vscode.MarkdownString(KEYWORD_DOCS[kw]);
    item.sortText = '0_' + kw;
    applyRange(item);
    items.push(item);
  }

  const print = new vscode.CompletionItem('print', vscode.CompletionItemKind.Function);
  print.detail = 'builtin function';
  print.documentation = new vscode.MarkdownString(
    '`print(…)` — print any number of values, space-separated, newline-terminated.'
  );
  print.insertText = new vscode.SnippetString('print(${1:value})');
  print.sortText = '0_print';
  applyRange(print);
  items.push(print);

  const range = new vscode.CompletionItem('range', vscode.CompletionItemKind.Function);
  range.detail = 'builtin function';
  range.documentation = new vscode.MarkdownString(
    '`range(stop)` / `range(start, stop)` / `range(start, stop, step)` — lazy int ' +
      'range for `for` loops and `in` membership. **Stop is exclusive** (default ' +
      'start=0, step=1), all arguments must be int, and `step` must not be 0.\n\n' +
      '```cstar\nfor i in range(5):\n    print(i\n)```'
  );
  range.insertText = new vscode.SnippetString('range(${1:stop})');
  range.sortText = '0_range';
  applyRange(range);
  items.push(range);

  // Stage 2B reserved call-only builtins (§8): like print/range — call
  // targets only, cannot be read as values or assigned.
  for (const name of Object.keys(BUILTIN_DOCS)) {
    const spec = BUILTIN_DOCS[name];
    const item = new vscode.CompletionItem(name, vscode.CompletionItemKind.Function);
    item.detail = SHADOWABLE_BUILTINS.has(name)
      ? 'builtin function (call-only, shadowable)'
      : 'builtin function (call-only, reserved)';
    item.documentation = new vscode.MarkdownString(spec.doc);
    item.insertText = new vscode.SnippetString(spec.sig);
    item.sortText = '0_' + name;
    applyRange(item);
    items.push(item);
  }

  // 0.2.1: the cross-scope construct itself. `variable` is contextual — NOT
  // reserved — so a plain-word duplicate is suppressed in the document-word
  // pass below; accepting this item inserts the whole qualified shape.
  const vqItem = new vscode.CompletionItem('variable', vscode.CompletionItemKind.Keyword);
  vqItem.detail = 'cstar contextual form — cross-scope variable access';
  vqItem.documentation = new vscode.MarkdownString(VARQUAL_DOC);
  vqItem.insertText = new vscode.SnippetString('variable.${1:global} ${2:name}');
  vqItem.sortText = '0_variable';
  applyRange(vqItem);
  items.push(vqItem);

  // 0.5: the contextual native declarations (SPEC §15.3), offered as their
  // whole shape like `variable` above.
  const cfItem = new vscode.CompletionItem('cfunc', vscode.CompletionItemKind.Keyword);
  cfItem.detail = 'cstar contextual form — C function';
  cfItem.documentation = new vscode.MarkdownString(NATIVE_DOCS.cfunc);
  cfItem.insertText = new vscode.SnippetString(
    'cfunc ${1:name}(${2:x}: ${3:int}) -> ${4:int}:\n\t${0:return x;}');
  cfItem.sortText = '0_cfunc';
  applyRange(cfItem);
  items.push(cfItem);
  const ciItem = new vscode.CompletionItem('cinclude', vscode.CompletionItemKind.Keyword);
  ciItem.detail = 'cstar contextual form — C header for cfunc bodies';
  ciItem.documentation = new vscode.MarkdownString(NATIVE_DOCS.cinclude);
  ciItem.insertText = new vscode.SnippetString('cinclude "<${1:math.h}>"');
  ciItem.sortText = '0_cinclude';
  applyRange(ciItem);
  items.push(ciItem);
  const exItem = new vscode.CompletionItem('extern', vscode.CompletionItemKind.Keyword);
  exItem.detail = 'cstar contextual form — functions in a shared library';
  exItem.documentation = new vscode.MarkdownString(NATIVE_DOCS.extern);
  exItem.insertText = new vscode.SnippetString(
    'extern "${1:m}":\n\t${2:cos}(${3:x}: ${4:float}) -> ${0:float}');
  exItem.sortText = '0_extern';
  applyRange(exItem);
  items.push(exItem);

  // Every identifier in the document: declarations (`name():` / `name(params):`
  // and `class Name:`) keep their kind; everything else is a variable. Keeps
  // the suggest box populated with real project symbols even when word-based
  // suggestions are disabled.
  const text = document.getText();
  const declared = new Map();
  for (const decl of functionDeclarations(text)) {
    if (!declared.has(decl.name)) declared.set(decl.name, decl.kind);
  }

  const seen = new Set();
  const wordRe = /[A-Za-z_][A-Za-z0-9_]*/g;
  let m;
  while ((m = wordRe.exec(text)) !== null) {
    const w = m[0];
    // `variable` gets the richer contextual item above (it is not reserved,
    // but offering both spellings as separate entries is just noise).
    if (RESERVED.has(w) || w === 'variable' || w === 'cfunc' || w === 'cinclude' ||
        w === 'extern' ||
        seen.has(w)) continue;
    seen.add(w);
    const kind = declared.get(w);
    let itemKind = vscode.CompletionItemKind.Variable;
    let detail = 'variable';
    if (kind === 'function') {
      itemKind = vscode.CompletionItemKind.Function;
      detail = 'function';
    } else if (kind === 'method') {
      itemKind = vscode.CompletionItemKind.Method;
      detail = 'method';
    } else if (kind === 'class') {
      itemKind = vscode.CompletionItemKind.Class;
      detail = 'class';
    }
    const item = new vscode.CompletionItem(w, itemKind);
    item.detail = detail;
    item.sortText = (kind ? '1_' : '2_') + w;
    applyRange(item);
    items.push(item);
  }

  return items;
}

// ---------------------------------------------------------------------------
// Line-comment toggling for BOTH styles: `#` and `//`
// ---------------------------------------------------------------------------
//
// VSCode's language configuration accepts exactly ONE `comments.lineComment`
// token (which is `#`, so the built-in Ctrl+/ keeps working as before), so
// lines commented with `//` are handled by this command instead. It is
// registered at runtime as `cstar.toggleLineComment`; bind it to a key in
// keybindings.json if you want one shortcut for both styles, e.g.
//   { "key": "ctrl+/", "command": "cstar.toggleLineComment",
//     "when": "editorTextFocus && editorLangId == cstar" }

function toggleLineComment() {
  try {
    const editor = vscode.window.activeTextEditor;
    if (!editor || editor.document.languageId !== 'cstar') return;
    const doc = editor.document;

    const selections = (editor.selections && editor.selections.length)
      ? editor.selections
      : (editor.selection ? [editor.selection] : []);
    if (!selections.length) return;

    let startLine = Number.MAX_SAFE_INTEGER;
    let endLine = -1;
    for (const sel of selections) {
      let s = sel.start.line;
      let e = sel.end.line;
      if (e > s && sel.end.character === 0) e--; // selection ends at col 0 of the next line
      if (s < startLine) startLine = s;
      if (e > endLine) endLine = e;
    }
    const total = doc.lineCount; // property (NOT a function) in the API
    if (endLine < startLine || startLine >= total) return;

    const lines = [];
    for (let i = startLine; i <= endLine && i < total; i++) {
      lines.push({ line: i, text: doc.lineAt(i).text });
    }

    const markerRe = /^(\s*)(#|\/\/)( ?)/;
    // All non-blank lines already commented (either style) → uncomment.
    const allCommented = lines.every(
      (l) => /^\s*$/.test(l.text) || markerRe.test(l.text)
    );

    const edit = editor.edit((builder) => {
      for (const l of lines) {
        if (allCommented) {
          const m = l.text.match(markerRe);
          if (m) {
            builder.replace(
              new vscode.Range(l.line, 0, l.line, l.text.length),
              m[1] + l.text.slice(m[0].length)
            );
          }
        } else if (!/^\s*$/.test(l.text)) {
          const indent = l.text.match(/^\s*/)[0];
          builder.replace(
            new vscode.Range(l.line, 0, l.line, l.text.length),
            indent + '# ' + l.text.slice(indent.length)
          );
        }
      }
    });
    if (edit && typeof edit.catch === 'function') {
      edit.catch((err) => {
        if (outputChannel) {
          outputChannel.appendLine(`toggle comment error: ${err && err.message}`);
        }
      });
    }
  } catch (err) {
    if (outputChannel) {
      outputChannel.appendLine(`toggle comment error: ${err && err.message}`);
    }
  }
}

// ---------------------------------------------------------------------------
// Live diagnostics (cstar check — parse + semantic only)
// ---------------------------------------------------------------------------

function schedule(doc, delay) {
  if (doc.languageId !== 'cstar' || doc.isClosed) return;
  if (!setting('diagnostics', true, doc.uri)) {
    clearPending(doc);
    diagCollection.delete(doc.uri);
    return;
  }
  clearPending(doc);
  const ms = delay !== undefined ? delay : setting('diagnosticsDelay', 400, doc.uri);
  const t = setTimeout(() => {
    pending.delete(doc.uri.toString());
    runCheck(doc);
  }, ms);
  pending.set(doc.uri.toString(), t);
}

function clearPending(doc) {
  const t = pending.get(doc.uri.toString());
  if (t !== undefined) {
    clearTimeout(t);
    pending.delete(doc.uri.toString());
  }
}

function cliCandidates() {
  const names = cliNames();
  if (cli.isExplicitPath(names[0])) return [names[0]];
  const list = [].concat(...names.map(cliLocations));
  return list.filter((v, i) => list.indexOf(v) === i);
}

function runCheck(doc) {
  if (doc.isClosed) return;
  const version = doc.version;
  const text = doc.getText();
  // The temp copy lives outside the project, so module imports must still
  // resolve as if the file were in its real folder. Run the check from the
  // document's own directory and put that directory first on $CSTAR_PATH;
  // $CSTAR_PROJECT makes it look for cstar.toml from there (SPEC §16.2).
  const docDir = path.dirname(doc.uri.fsPath);
  const tmpFile = path.join(
    os.tmpdir(),
    `cstar-check-${process.pid}-${++checkCounter}-${Date.now()}.cst`
  );

  fs.writeFile(tmpFile, text, (err) => {
    if (err) {
      outputChannel.appendLine(`cannot write temp file: ${err.message}`);
      return;
    }
    const cleanup = () => fs.unlink(tmpFile, () => {});
    const candidates = cliCandidates();

    const attempt = (i) => {
      if (i >= candidates.length) {
        if (!cliWarned) {
          cliWarned = true;
          vscode.window.showWarningMessage(
            'cstar CLI not found — live error diagnostics are disabled. ' +
              'Set "cstar.executable" in Settings.'
          );
          outputChannel.appendLine(
            'cstar CLI not found; tried: ' + candidates.join(', ')
          );
        }
        cleanup();
        return;
      }

      let settled = false;
      let stderr = '';
      const child = spawn(candidates[i], ['check', tmpFile], {
        cwd: docDir,
        env: Object.assign({}, process.env, {
          CSTAR_PROJECT: docDir,
          // ';' on Windows, ':' elsewhere (SPEC §14.2).
          CSTAR_PATH: [docDir, process.env.CSTAR_PATH]
            .filter(Boolean)
            .join(path.delimiter),
        }),
      });
      child.stdout.on('data', () => {});
      child.stderr.on('data', (d) => {
        stderr += d;
      });
      child.on('error', () => {
        if (settled) return;
        settled = true;
        attempt(i + 1); // not found at this candidate — try the next one
      });
      child.on('close', (code) => {
        if (settled) return;
        settled = true;
        cleanup();
        if (code === 0 || code === 1) {
          applyDiagnostics(doc, version, code === 1 ? stderr : '');
        } else {
          outputChannel.appendLine(
            `cstar check exited ${code}: ${stderr.trim()}`
          );
        }
      });
    };

    attempt(0);
  });
}

const LOCATED_ERROR = /^(.+?):(\d+):(\d+): error: (.+)$/;

function applyDiagnostics(doc, version, stderr) {
  try {
    applyDiagnosticsInner(doc, version, stderr);
  } catch (err) {
    // Never let a diagnostics failure fail silently again.
    outputChannel.appendLine(`diagnostics error: ${err && err.message}`);
  }
}

function applyDiagnosticsInner(doc, version, stderr) {
  // Discard stale results: the document changed while checking, and a newer
  // check has already been scheduled by the change events.
  if (doc.isClosed || doc.version !== version) return;

  /** @type {vscode.Diagnostic[]} */
  const diags = [];
  const totalLines = doc.lineCount; // property (NOT a function) in the API
  for (const line of stderr.split('\n')) {
    const m = line.match(LOCATED_ERROR);
    if (!m) continue;
    const lineIdx = Math.max(0, parseInt(m[2], 10) - 1);
    if (lineIdx >= totalLines) continue;
    const textLine = doc.lineAt(lineIdx);
    const src = textLine.text;
    let start = Math.max(0, parseInt(m[3], 10) - 1);
    if (start > src.length) start = src.length;
    let end = start;
    while (end < src.length && /[A-Za-z0-9_]/.test(src[end])) end++;
    if (end === start) {
      if (start < src.length) {
        end = start + 1;              // non-word char at start: single-char range
      } else if (start > 0) {
        start--; end = start + 1;     // at/past end of line: cover the last char
      }                               // empty line: keep zero-width range 0..0
    }
    if (end > src.length) end = src.length;
    const range = new vscode.Range(lineIdx, start, lineIdx, Math.max(end, start));
    const d = new vscode.Diagnostic(range, m[4], vscode.DiagnosticSeverity.Error);
    d.source = 'cstar';
    diags.push(d);
    if (diags.length >= 200) break;
  }
  diagCollection.set(doc.uri, diags);
}

// ---------------------------------------------------------------------------
// Hover — the same contract docs as completions, shown on pointer-over
// ---------------------------------------------------------------------------

/** Completion signatures carry snippet placeholders; a hover shows plain
 * source: `${1:iterable}` → `iterable`, `${1}` → ``. */
function hoverSig(sig) {
  return sig.replace(/\$\{\d+:([^}]*)\}/g, '$1').replace(/\$\{\d+\}/g, '');
}

const BUILTIN_HOVER_FOOTER =
  '*cstar builtin — call-only and reserved; arity and named arguments are\n' +
  'checked at compile time (SPEC §5.11).*\n';

// `print`/`range` keep their bespoke completion items (M1/2A — the completion
// loop skips them); hover-only mirrors here so pointer-over is complete.
const LEGACY_HOVER_DOCS = {
  'print': {
    sig: 'print(${1:value})',
    doc: '`print(...)` — print any number of values, space-separated, ' +
      'newline-terminated. Displays use each value\'s display form (text ' +
      'unquoted; bytes as `b"..."`).',
  },
  'range': {
    sig: 'range(${1:stop})',
    doc: '`range(stop)` / `range(start, stop)` / `range(start, stop, step)` — ' +
      'lazy int range for `for` loops and `in` membership. **Stop is ' +
      'exclusive** (default start=0, step=1), all arguments must be int, and ' +
      '`step` must not be 0.\n\n```cstar\nfor i in range(5):\n    print(i\n)```',
  },
};

/** User function/method/class declarations in the open document, keyed by
 * name, with the declaration signature and 0-based line. */
function userDecls(document) {
  const out = new Map();
  for (const decl of functionDeclarations(document.getText())) {
    out.set(decl.name, decl);
  }
  return out;
}

function provideHover(document, position) {
  const range = document.getWordRangeAtPosition(position);
  if (!range) return undefined;
  const word = document.getText(range);
  if (!word) return undefined;
  const lineText = document.lineAt(position.line).text;

  // Builtins (all eighty-seven: legacy + parity + stubs + the rejected
  // trio + the shadowable args/env/buffer/buffer_from/proc_open/json_text/
  // json_parse/tcp_connect/tcp_listen) — signature
  // (placeholders stripped) + the full contract doc. A shadowable builtin is
  // shown only in call position: `*args` or `env = …` is the user's own
  // binding (SPEC §3.5).
  const b = BUILTIN_DOCS[word] || LEGACY_HOVER_DOCS[word];
  const isCall = /^\s*\(/.test(lineText.slice(range.end.character));
  if (b && (!SHADOWABLE_BUILTINS.has(word) || isCall)) {
    const md = new vscode.MarkdownString();
    md.appendCodeblock(hoverSig(b.sig), 'cstar');
    md.appendMarkdown(b.doc + '\n\n' + BUILTIN_HOVER_FOOTER);
    return new vscode.Hover(md, range);
  }

  // The twelve builtin exception classes.
  const exc = EXCEPTION_DOCS[word];
  if (exc) {
    const md = new vscode.MarkdownString();
    md.appendCodeblock(word, 'cstar');
    md.appendMarkdown(
      exc + '\n\n*cstar builtin exception class — catch with exact class identity\n' +
      '(`except ' + word + ' as e:`); instances expose `.type` and `.message`\n' +
      '(SPEC §6.10).*\n');
    return new vscode.Hover(md, range);
  }

  // Keywords — including True/False/None, global/nonlocal, the try family
  // and the retired `->` operator (still shown as an error helper).
  const k = KEYWORD_DOCS[word];
  if (k) {
    const md = new vscode.MarkdownString();
    md.appendMarkdown(k + '\n');
    return new vscode.Hover(md, range);
  }

  // `.method` right of a dot — every type's contract for that name.
  if (METHOD_DOCS[word] && /\.\s*$/.test(lineText.slice(0, range.start.character))) {
    const md = new vscode.MarkdownString();
    md.appendMarkdown('**Method of** `' + METHOD_DOCS[word].types + '`\n\n' +
                      METHOD_DOCS[word].doc + '\n');
    return new vscode.Hover(md, range);
  }

  // `variable.<qualifier>` — hover the `variable` token for the form help.
  if (word === 'variable' && /^\s*\./.test(lineText.slice(range.end.character))) {
    const md = new vscode.MarkdownString();
    md.appendMarkdown(VARQUAL_DOC + '\n');
    return new vscode.Hover(md, range);
  }

  // 0.5: `cfunc` / `cinclude` / `extern` in their declaration shape
  // (SPEC §15.3, §15.4).
  if (NATIVE_DOCS[word] && NATIVE_DECL_RE[word].test(lineText) &&
      /^\s*$/.test(lineText.slice(0, range.start.character))) {
    const md = new vscode.MarkdownString();
    md.appendMarkdown(NATIVE_DOCS[word] + '\n');
    return new vscode.Hover(md, range);
  }

  // User functions and classes — their declaration signature + location.
  const d = userDecls(document).get(word);
  if (d) {
    const md = new vscode.MarkdownString();
    md.appendCodeblock(d.sig, 'cstar');
    let note;
    if (d.kind === 'method') {
      note = '*Declared at line ' + (d.line + 1) + '. Methods take an explicit `self`;\n' +
        'fields are dynamic; no inheritance (SPEC §8).*\n';
    } else if (d.kind === 'class') {
      note = '*Declared at line ' + (d.line + 1) + '. Classes are constructed with the\n' +
        'call operator (`Class(args)`); fields are dynamic; no inheritance (SPEC §8).*\n';
    } else {
      note = '*Declared at line ' + (d.line + 1) + '. Named `name():` / `name(params):`\n' +
        'declarations only — cstar has no lambdas; callbacks are passed as named\n' +
        'functions.*\n';
    }
    md.appendMarkdown(note);
    return new vscode.Hover(md, range);
  }

  return undefined;
}

module.exports = {
  activate,
  deactivate,
  // Internal helpers, exported only for test/smoke.js.
  _test: { setting, cliNames, cliCandidates, resolveModule, runCommandFor },
};
