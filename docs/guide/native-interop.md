# Native interop: C functions

> **Status: in development for 0.5.** This page describes what works on the
> development branch today: C functions (`cfunc`) with number, `bool`, `text`
> and `bytes` types, raising from C with `cstar_raise`, and `cinclude` for
> system and local headers. The rest of SPEC §15 is still being built:
> `extern` libraries, `ptr`, `buffer` and other-process memory. Until each part
> lands, using it gives `C type '<t>' is not supported yet`. The normative
> rules are in [SPEC §15](../../SPEC.md#15-native-interop-v05).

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
| `None` | `void` | — | `None` |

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
