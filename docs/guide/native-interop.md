# Native interop: C functions and extern libraries

> **Status: in development for 0.5.** This page describes what works on the
> development branch today, on Linux and Windows: C functions (`cfunc`),
> raising from C with `cstar_raise`, `cinclude` for system and local headers,
> `extern` blocks that call functions in shared libraries, `ptr` values,
> `buffer` memory and reading and writing another process's memory. That is
> all of SPEC §15. The normative rules are in
> [SPEC §15](../../SPEC.md#15-native-interop-v05).

A C function is a function whose body is written in C. You give each parameter
a C type, and cstar checks and converts the arguments at every call, runs your
C code at full C speed, and converts the result back.

```python
cinclude "<math.h>"

cfunc hyp(a: float, b: float) -> float:
    return sqrt(a * a + b * b);

cfunc popcount(x: u64) -> int:
    int n = 0;
    while (x) { n += x & 1; x >>= 1; }
    return n;

print(hyp(3, 4))
print(popcount(255), popcount(1024))
```

Output:

```text
5.0
8 1
```

## The declaration

`cfunc NAME(param: ctype, …) -> ctype:` goes at the top level of a file. The
body is every following line that is blank or indented deeper than the `cfunc`
line. It ends at the first line that is not, so a C line written at column 0
(a `#define`, say) ends the body; indent it like the rest.

- Every parameter needs a C type. Defaults, `*args` and `**kwargs` are not
  allowed.
- With no `->`, the function returns `None`.
- The body is C, compiled as it is: `//` and `/* */` are C comments there,
  strings are C strings, and cstar's indentation rules do not apply.
- Don't use names starting with `cs_`, `CS_` or `__cs` in C code: the
  generated program uses them.
- `cfunc`, `cinclude` and `extern` are not reserved. Outside these shapes they
  are ordinary names.

## C types

| Type | C type | Accepts | Returns |
|---|---|---|---|
| `int`, `i64` | `int64_t` | `int` (not `bool`) | `int` |
| `i32`, `i16`, `i8` | `int32_t`, `int16_t`, `int8_t` | `int` in range | `int` |
| `u32`, `u16`, `u8` | `uint32_t`, `uint16_t`, `uint8_t` | `int` in `0 … 2ⁿ−1` | `int` |
| `u64`, `usize` | `uint64_t`, `size_t` | `int` ≥ 0 | `int`; above 2⁶³−1 raises |
| `float`, `f64` | `double` | `float` or `int` | `float` |
| `f32` | `float` | as `float`, rounded to `float` | `float` |
| `bool` | `bool` | `bool` only | `bool` |
| `text` | `const char*` | `text` without NUL bytes | `text`; `NULL` gives `None` |
| `bytes` | `const uint8_t*` plus `<name>_len` | `bytes` | not allowed as a result |
| `buffer` | `uint8_t*` plus `<name>_len` | `buffer` ([below](#buffers)) | not allowed as a result |
| `ptr` | `void*` | `ptr`, or `None` for `NULL` | `ptr`; `NULL` gives `None` |
| `None` | `void` | — | `None` |

In an `extern` declaration a `bytes` parameter is a single `const void*` and a
`buffer` parameter a single `void*`: see
[Matching the C declaration](#matching-the-c-declaration).

## Text and bytes

A `text` parameter reaches C as a NUL-terminated **copy**, valid for the call
only: don't keep the pointer after the body returns. A `bytes` parameter `d`
becomes two C parameters, `const uint8_t* d` and `size_t d_len`. It is not
copied, so it is read-only, and it may contain NUL bytes. Because `d_len` is a
parameter name, declaring another parameter called `d_len` is a
`duplicate parameter` error.

A `text` result is copied as soon as the body returns, so returning a
`static` buffer is safe: the next call may overwrite the buffer without
changing the text you already have. The bytes up to the first NUL must be
valid UTF-8, and `NULL` gives `None`.

```python
cinclude "<stdio.h>"

cfunc count_byte(data: bytes, b: u8) -> usize:
    size_t n = 0;
    for (size_t i = 0; i < data_len; i++) n += data[i] == b;
    return n;

cfunc greet(name: text) -> text:
    static char out[256];
    snprintf(out, sizeof out, "hello, %s", name);
    return out;

print(count_byte(b"banana", 97))
print(greet("cstar"))
try:
    greet("a\0b")
except ValueError as e:
    print(e)
```

Output:

```text
3
hello, cstar
ValueError: greet() argument 'name' contains a NUL byte
```

A result that is not valid UTF-8 raises `ValueError: <f>() returned invalid
UTF-8`. Return `bytes` data through a `text` only when it is text.

## Raising from C

A body can raise a cstar exception with `cstar_raise(class, message)`. The
class is the name of a builtin exception class. An unknown name, or `NULL`,
means `RuntimeError`. The exception is raised at the cstar line of the call,
and `cstar_raise` does not return:

```python
cinclude "<stdlib.h>"

cfunc parse_port(s: text) -> int:
    char* end;
    long v = strtol(s, &end, 10);
    if (*s == 0 || *end != 0 || v < 1 || v > 65535)
        cstar_raise("ValueError", "not a port number");
    return v;

print(parse_port("8080"))
try:
    parse_port("http")
except ValueError as e:
    print(e)
```

Output:

```text
8080
ValueError: not a port number
```

A `NULL` message is an empty message, and bytes in the message that are not
valid UTF-8 become U+FFFD. The copies cstar made for the call are reclaimed
when it raises. C resources the body still holds are not: free them before
calling `cstar_raise`.

## Calling it

A C function is an ordinary function value: named arguments, `f = g`, lists of
functions, imports and arity errors work as for any function. A bad argument
raises at the line of the call, naming the leftmost bad argument:

```python
cfunc clamp(x: int, lo: i32, hi: i32) -> int:
    return x < lo ? lo : x > hi ? hi : x;

print(clamp(15, 0, 10), clamp(hi=10, lo=0, x=-3))
try:
    clamp(1, 0, 3000000000)
except ValueError as e:
    print(e)
try:
    clamp(True, 0, 1)
except TypeError as e:
    print(e)
```

Output:

```text
10 0
ValueError: clamp() argument 'hi' out of range for i32: 3000000000
TypeError: clamp() argument 'x' must be int, got bool
```

## Headers

`cinclude "<header>"` adds `#include <header>` before every C body.
`cinclude "file.h"` adds a local header, found relative to the folder of the
`.cst` file that names it; a missing one is the compile error
`cannot find header '<file>'`. Each header is included once, however many
modules name it. `<stdint.h>`, `<stddef.h>`, `<stdbool.h>` and `<string.h>`
are always included. The C library, the math library and the OS API the
program already links against can be called; there is no `-l` option.

`cstar run` caches the compiled program. A local header's contents are part
of the cache key, and so are the local headers it includes with
`#include "…"`, followed recursively. Editing any of them recompiles the
program on the next run. System headers (`<…>`) are not part of the key.

## Errors in C code

`run` and `build` compile the C body with clang, and clang's errors and
warnings name the `.cst` file and line. A C error fails the build with exit
code 1. A warning is shown and the program still runs. A run served from the
cache does not compile, so it shows no warnings.

Before clang runs, cstar checks that the `{` and `}` of each body balance,
outside C strings, character literals and comments. An unbalanced body is the
compile error `cfunc '<f>' has unbalanced braces in its C body`, so the error
names your `.cst` line and not the generated code. `cstar check` does not run
clang: it checks the declaration and the braces, but not the C code.

C code is trusted. A wrong type, an out-of-bounds write or a dangling pointer
in a C body is undefined behaviour; cstar checks only the boundary.

## extern blocks

An `extern` block declares functions that live in a shared library. Each
indented line is one declaration, `NAME(param: ctype, …) [-> ctype] [as ALIAS]`,
with the same C types as a C function. The function is called through a typed
C function pointer: there is no C body and no foreign-function library.

```python
extern "c":
    strlen(s: text) -> usize
    abs(n: i32) -> i32 as c_abs

extern "m":
    cos(x: float) -> float
    hypot(x: float, y: float) -> float

print(strlen("héllo"), c_abs(-7))
print(cos(0), hypot(y=4.0, x=3.0))
```

Output:

```text
6 7
1.0 5.0
```

- The cstar name is the alias when `as ALIAS` is given, else `NAME`. The C
  symbol is always `NAME`, so `as` lets you call a C function whose name is
  already taken, as `abs` is by the builtin.
- A declaration is an ordinary function value, like a C function: named
  arguments, `f = cos`, imports and arity errors all work.
- The block goes at the top level, and it needs at least one declaration.
- Each argument is checked and converted as for a C function, and `strlen`
  counts UTF-8 bytes: `"héllo"` is 6.

### Library names

A block names one or more libraries. Each string becomes a list of file names
to try on the current OS, and the first row of this table that matches
applies:

| String | Linux | Windows |
|---|---|---|
| `"c"`, `"m"` | `libc.so.6`, `libm.so.6` | `ucrtbase.dll` |
| ends in `.so` or `.so.N…` | the string | skipped |
| ends in `.dll` (any letter case) | skipped | the string |
| has a folder part (`/` or `\`) | the string | the string |
| bare name `x` | `libx.so`, `x.so` | `x.dll`, `libx.dll` |

A suffix decides the OS for a path too, so one block can name a library for
each OS: `extern "lib/scan.so", "lib/scan.dll":` tries `lib/scan.so` on Linux
and `lib/scan.dll` on Windows. A relative path with a folder part is resolved
from the folder of the `.cst` file that declares the block, when the program
is compiled. A built program therefore loads the library from that absolute
path, wherever it is run from. Write `"./x.so"` for a library next to the
`.cst` file.

The library is searched for as the OS does it. On Linux each name goes to
`dlopen`, which uses `LD_LIBRARY_PATH`, the loader cache, `/lib` and
`/usr/lib`. Neither OS searches the current folder, so a library outside the
system folders needs a path.

`cstar run` caches the compiled program by its path as given and by the
resolved library paths, so the same program text next to a different library
is a different cached program.

### When the library loads

A library is loaded at the first call of any function from its block, and
each function's symbol is resolved at its first call. After that a call is a
direct call through the typed pointer. Loaded libraries stay loaded until the
program exits.

A failed load or lookup raises `OSError` at that call, and the next call tries
again, so `try`/`except` can test whether a library is present. Arguments are
checked before anything is loaded, so an argument error is the same whether
the library exists or not:

```python
extern "nosuchlib":
    frob(x: i32) -> i32

extern "m":
    no_such_function() -> float

for attempt in range(2):
    try:
        frob(1)
    except OSError as e:
        print(e)
try:
    no_such_function()
except OSError as e:
    print(e)
try:
    frob("one")
except TypeError as e:
    print(e)
```

Output (Linux; the names tried differ by OS):

```text
OSError: cannot load library 'nosuchlib' (tried libnosuchlib.so, nosuchlib.so)
OSError: cannot load library 'nosuchlib' (tried libnosuchlib.so, nosuchlib.so)
OSError: function 'no_such_function' not found in library 'm'
TypeError: frob() argument 'x' must be int, got text
```

The messages name the block's first string. When every string is skipped on
the current OS (a block naming only `.dll` files, run on Linux), the program
still compiles, and a call raises
`cannot load library '<lib>' (no file name for this OS)`. A program can carry
a block for each OS and call only the one that applies.

### Matching the C declaration

cstar cannot read the library's header, so the declaration must match the C
function exactly. A wrong type or parameter count is undefined behaviour, not
an error. Translate C types like this:

| C | cstar |
|---|---|
| `int` | `i32` |
| `long` | `i64` on Linux; `i32` on Windows, where `long` is 32 bits |
| `long long`, `int64_t` | `i64` |
| `unsigned`, `uint32_t` | `u32` |
| `size_t` | `usize` |
| `double` / `float` | `float` / `f32` |
| `const char*` (NUL-terminated text) | `text` |
| `const void*` / `const uint8_t*` with a length | `bytes`, plus the length as a `usize` parameter |
| `void*` / `uint8_t*` memory that C fills, with a length | `buffer`, plus the length as a `usize` parameter |
| any other pointer (`FILE*`, `void*`, a handle) | `ptr` |
| `void` result | no `->` |

A `bytes` or `buffer` parameter is passed as a single pointer, without a copy
and without its length: the C function's own signature says where the length goes, and
you pass it as a separate argument, usually `len(data)`.

**Variadic functions** such as `printf`, `snprintf` and `ioctl` cannot be
declared: calling one through a fixed signature is undefined behaviour. Write
a C function (`cfunc`) that calls them instead.

## ptr values

A `ptr` holds a C pointer that cstar does not look inside: a handle, an
object, an allocation. It displays as `<ptr 0x…>`, `p.address` reads the
address as an `int`, and `==`, `!=` and `is` compare addresses. A `ptr` is
hashable and always truthy. A `NULL` result is `None`, and `None` passes
`NULL`:

```python
extern "c":
    malloc(size: usize) -> ptr
    memset(p: ptr, c: i32, n: usize) -> ptr
    free(p: ptr)

p = malloc(64)
print(type(p), p.address != 0, p == p)
print(memset(p, 0, 64) == p)
free(p)
free(None)
```

Output:

```text
ptr True True
True
```

- A `ptr` keeps nothing alive. Freeing what it points to is your job, and a
  freed `ptr` is a dangling pointer, as in C.
- There is no arithmetic on a `ptr` and no way to make one from an `int`.
- `p.address` is the 64-bit pattern read as a signed number. An address at or
  above 2⁶³ is negative, so the C sentinel `(void*)-1` reads as `-1`. That is
  how to test `mmap`'s `MAP_FAILED` (Linux):

<!-- no-run -->
```python
extern "c":
    mmap(addr: ptr, length: usize, prot: i32, flags: i32, fd: i32, offset: i64) -> ptr
    munmap(addr: ptr, length: usize) -> i32

p = mmap(None, 4096, 3, 34, -1, 0)     # PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS
if p.address == -1:
    print("mmap failed")
else:
    print("mapped", munmap(p, 4096))
```

## Buffers

A `buffer` is fixed-length, mutable memory: `buffer(n)` makes `n` zero bytes
and `buffer_from(x)` copies a `bytes` or another buffer. It is the type to use
when C fills memory for you, or when you build or parse a binary format. A
buffer indexes, slices and iterates like `bytes` (a slice is a new `bytes`),
`b[i] = v` writes one byte, and typed methods read and write whole numbers:
`read_T(offset)` and `write_T(offset, value)` for `u8 i8 u16 i16 u32 i32 u64
i64 f32 f64`, little-endian, with `_be` versions for big-endian. Offsets need no
alignment, but every access must lie inside the buffer.

Passed to a parameter of type `buffer`, C gets a pointer to the storage itself,
with no copy, so what C writes is there after the call. In a `cfunc` the
length comes as `<name>_len`; an `extern` gets only the pointer:

```python
extern "c":
    memset(p: buffer, c: i32, n: usize) -> ptr

cfunc checksum(b: buffer) -> u32:
    uint32_t s = 0;
    for (size_t i = 0; i < b_len; i++) s = s * 31 + b[i];
    return s;

cfunc swap16(b: buffer) -> None:
    for (size_t i = 0; i + 1 < b_len; i += 2) {
        uint8_t t = b[i]; b[i] = b[i + 1]; b[i + 1] = t;
    }

b = buffer(6)
memset(b, 65, len(b))
print(bytes(b), checksum(b))
b.write_u16(0, 258)
b.write_f32_be(2, 1.5)
swap16(b)
print(list(b), b.read_u16_be(0))
```

Output:

```text
b"AAAAAA" 1922924640
[1, 2, 192, 63, 0, 0] 258
```

- `b.ptr()` is the storage address as a `ptr`, for a C function that takes a
  plain pointer. Even an empty buffer has an address.
- The storage never moves while the buffer is alive, and the collector frees
  it when the buffer is no longer reachable. A `ptr` from `b.ptr()` does
  **not** keep the buffer alive: if C keeps the address after the call, keep a
  reference to `b` for as long as C uses it.
- `read_u64` raises `ValueError` for a value above 2⁶³−1; `read_i64` gives the
  same 64 bits as a signed number. A write raises `ValueError` when the value
  does not fit the type; `write_f32` rounds to the nearest `f32`.
- A buffer is never equal to a `bytes` and cannot be a map key or set member.

## Other processes

`proc_open(pid)` opens the memory of another process, or of the program
itself, for reading and writing. Addresses are plain `int`s: a debugger, a
symbol table or the other program tells you where to look (cstar 0.5 has no
memory maps or scanning).

<!-- no-run -->
```python
a = args()
p = proc_open(int(a[0]))
address = int(a[1])
before = p.read(address, 8)          # a new bytes of exactly 8 bytes
b = buffer_from(before)
b.write_i64(0, b.read_i64(0) + 1)    # change it with the buffer methods
p.write(address, b)                  # a bytes or a buffer
print(list(before), list(p.read(address, 8)))
p.close()
```

- **Who may open whom is the OS's decision.** On Linux it is the ptrace
  access check: the same user, and with Yama's common `ptrace_scope = 1` only
  your own descendants, unless the other program allows it
  (`prctl(PR_SET_PTRACER, …)`) or you have `CAP_SYS_PTRACE`. On Windows,
  `OpenProcess` usually opens a process of the same user, and refuses
  elevated and protected ones. A refusal is
  `OSError: permission denied for process <pid>`; an id that is no process is
  `no process with id <pid>`. A program may always open itself.
- **All or nothing.** A read returns exactly `n` bytes or raises
  `OSError: cannot read <n> bytes at 0x<addr> in process <pid>`; a write
  either writes every byte or changes nothing (`cannot write …`): a write
  first reads the range, and puts it back if the write stops part-way.
- **Read-only pages.** On Linux a read-only page is never written. On
  Windows, `WriteProcessMemory` may write some read-only pages.
- **A process that exits** after `proc_open`: on Linux the next read or write
  raises `no process with id <pid>`; on Windows the handle stays valid and the
  read or write raises `cannot read …`/`cannot write …`.
- **Closing.** `p.close()` releases the handle (closing twice is allowed);
  using the process afterwards raises `OSError: read() on a closed process`.
  The collector closes the handle of a process that is no longer reachable.
  On Linux no handle is held at all: `proc_open` only runs the access check.
- A `process` displays as `<process <pid>>`, compares by identity and cannot
  be a map key or set member.

## extern on Windows

On Windows, `"c"` and `"m"` both mean `ucrtbase.dll`, and a library is
loaded with `LoadLibraryExW` and `LOAD_LIBRARY_SEARCH_DEFAULT_DIRS`: the
program's folder and System32. `PATH` and the current folder are not
searched. With `cstar run` the program's folder is the run cache, not the
`.cst` file's folder. To ship a DLL with a script, put it next to the `.cst`
file and name it with a path, `extern "./scan.dll":`, which is resolved from
the `.cst` file's folder (on Windows, written with `\` only: the names tried
in an error show `C:\tools\scan\.\scan.dll`). A program made with
`cstar build` also finds a DLL by its bare name in the `.exe`'s own folder,
so `extern "scan":` works when `scan.dll` is shipped next to `scan.exe`.
