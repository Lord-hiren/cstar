# Native interop: C functions

> **Status: in development for 0.5.** This page describes what works on the
> development branch today: C functions (`cfunc`) with number and `bool` types,
> and `cinclude "<header>"`. The rest of SPEC §15 is still being built: `text`
> and `bytes` parameters, raising from C, local headers, `extern` libraries,
> `buffer` and other-process memory. Until each part lands, using it gives
> `C type '<t>' is not supported yet` (or `local header '<file>' is not
> supported yet`). The normative rules are in [SPEC §15](../../SPEC.md#15-native-interop-v05).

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
| `None` | `void` | — | `None` |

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

`cinclude "<header>"` adds `#include <header>` before every C body. Each
header is included once, however many modules name it. `<stdint.h>`,
`<stddef.h>`, `<stdbool.h>` and `<string.h>` are always included. The C
library, the math library and the OS API the program already links against
can be called; there is no `-l` option.

## Errors in C code

`run` and `build` compile the C body with clang, and clang's errors and
warnings name the `.cst` file and line. A C error fails the build with exit
code 1. `cstar check` does not run clang, so it checks the declaration but not
the C code.

C code is trusted. A wrong type, an out-of-bounds write or a dangling pointer
in a C body is undefined behaviour; cstar checks only the boundary.
