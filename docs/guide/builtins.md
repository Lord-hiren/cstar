# Builtins guide

cstar has **ninety-two** builtins. Seventy-eight of the names are reserved; the
other fourteen, `args`, `env`, `buffer`, `buffer_from`, `proc_open`, `json_text`,
`json_parse`, `tcp_connect`, `tcp_listen`, `after`, `every`, `run_loop`,
`stop_loop` and `http_app`, give way to your own names (below). This page is a
working reference:
what each one does, the shapes that are easy to get wrong, and the deviations
from Python. The normative text is SPEC §5.11 (per-builtin error wording is
there too); the method tables are SPEC §5.10.

## The rules that apply to every builtin

1. **Call-only.** A builtin can only appear as the target of a call. You cannot
   read one as a value (`f = sorted`, `map(str, xs)`, `callable(print)`),
   assign
   to it, declare a function or parameter with its name, or use it as a loop
   variable. A bare read is reported as `undefined variable 'sorted'`. Pass a
   named function declaration (`name(…):`) wherever Python would take a callable (`key=`, `map`,
   `filter`). There are no lambdas.
2. **Compile-time checks.** Arity and named arguments are validated when you
   compile: `'abs' expects at most 1 argument(s), got 2`,
   `'round' has no named argument 'nd'`.
3. **Zero overhead.** Each builtin compiles to one direct C call; nothing is
   emitted for builtins a program does not use
   ([performance](../performance/optimization.md) §11).
4. **The original fifteen take no named arguments** at all
   (`builtin 'print' does not take named arguments`), and neither do the
   network, vector, event-loop, `args`, `env`, `buffer` and `buffer_from` builtins. The Python-parity ones use
   their documented slot names (`round(number=2.5, ndigits=0)`).
5. **Fourteen builtins are shadowable** (0.7.0, SPEC §3.5): `args`, `env`, `buffer`, `buffer_from`, `proc_open`, `json_parse`,
   `json_text`, `tcp_connect`, `tcp_listen`, `after`, `every`, `run_loop`,
   `stop_loop` and `http_app` are shadowable.
   They are the only builtins whose names you may use
   yourself: a parameter (`*args`), variable, function or import with one of
   these names simply wins in its scope, and only a call with no such binding
   reaches the builtin.

## Quick reference

### Core, environment and network (the original fifteen plus the HTTP builtins)

| Call | Result |
|---|---|
| `print(a, b, …)` | writes the display forms joined by a space + newline; returns `None` |
| `len(x)` | `int`: code points of `text`, bytes of `bytes`, element count of collections |
| `str(x)` | the display form as `text` (works for every type) |
| `int(x)` | from `int`/`float` (truncates)/`bool`/`text`/`bytes` (strict decimal) |
| `float(x)` | from `int`/`float`/`bool`/`text`/`bytes` |
| `bool(x)` | truthiness; never raises |
| `type(x)` | the type name as `text` — `"none"` for `None`; the class name for instances |
| `range(stop)` / `range(start, stop[, step])` | lazy range of `int`s; zero step is an error |
| `encode(t)` / `decode(b)` | `text` ⇄ `bytes` (UTF-8; `decode` validates) |
| `set()` / `set(iterable)` | a `set` (a `map` contributes its keys) |
| `collect()` | forces garbage collection, returns blocks freed |
| `input()` / `input(prompt)` | one line from stdin as `text` (newline stripped); `None` at end of input |
| `time()` | wall-clock seconds since the epoch (`float`) |
| `clock()` | monotonic seconds (`float`), for measuring intervals |
| `http_get(url[, headers])` | HTTP GET `url`; returns `STATUS\nBODY` — the status code (`0` + curl error text when the connection itself fails), a newline, the raw body |
| `http_post(url, body[, headers])` | POST `body` (`None` = empty body) to `url`; returns `STATUS\nBODY` like `http_get` |
| `url_encode(text)` | percent-encoding for query strings / form bodies: `A-Za-z0-9-_.~` stay literal, every other byte → `%XX` (uppercase hex) |
| `args()` | a new `list` of the program's arguments as `text`, without the program name: `cstar run scan.cst host 80` → `["host", "80"]`, the same for a built `./scan host 80` (0.7.0) |
| `env(name[, default])` | the environment variable as `text`, or `default` (`None` when omitted) if it is not set; a variable set to `""` returns `""`; read-only (0.7.0) |

The network builtins are libcurl-backed and share one persistent keep-alive
handle per process (HTTP/3 preferred, HTTP/2 fallback via ALPN, TCP fast
open), so every call after the first skips the TCP + TLS handshake. `headers`
is `None` or a `text` of newline-separated `Name: value` lines (Burp-style
raw header blocks). A POST with a body defaults to
`Content-Type: application/json` unless `headers` supplies its own
`Content-Type`. See [sqli.md](sqli.md) for worked SQL-injection examples
against a local lab on `http://127.0.0.1:8080`, and
[modules](modules.md#a-library-module-built-on-http) for a library module
built on `http_post`.

### Program arguments and environment: `args`, `env` (0.7.0)

`args()` returns the arguments that follow the program on the command line —
after the source file for `cstar run`, after the executable for a built
program — as a new list of text. Option-like (`-x`) and empty arguments pass
through as they are. `env(name)` reads an environment variable;
`env(name, default)` gives a fallback for an unset one:

```python
targets = args()                      # [] when the program gets no arguments
if len(targets) == 0:
    print("usage: scan HOST [PORT]")
proxy = env("CSTAR_DOC_UNSET_PROXY", "direct")
print(proxy)
```

```text
usage: scan HOST [PORT]
direct
```

Both names stay usable as your own: `count(*args):` and `env = load()` are
ordinary bindings, and inside their scope `args`/`env` mean your value, not the
builtin (SPEC §3.5). On Windows the arguments and values are read as UTF-8
whatever the console code page, and variable names are case-insensitive
(`env("path")` finds `PATH`).

### Raw memory: `buffer`, `buffer_from` (0.7.0)

`buffer(n)` makes `n` zero bytes of fixed-length, mutable memory, and
`buffer_from(x)` copies a `bytes` or another buffer into a new one. A buffer
indexes, slices and iterates like `bytes`, but `b[i] = v` writes a byte, and
its methods read and write whole numbers in binary form: `read_u32(offset)`,
`write_i16_be(offset, v)` and so on for `u8 i8 u16 i16 u32 i32 u64 i64 f32 f64`
(little-endian; `_be` for big-endian), plus `read(offset, n)`,
`write(offset, data)` and `ptr()`:

```python
hdr = buffer(8)
hdr.write_u16_be(0, 443)            # a port, in network byte order
hdr.write_u32(4, 3232235777)        # 192.168.1.1 as a little-endian u32
print(hdr[0], hdr[1], hdr.read_u16_be(0), hdr.read_u32(4))
print(bytes(hdr[4:8]), len(hdr), hdr)
```

```text
1 187 443 3232235777
b"\x01\x01\xa8\xc0" 8 <buffer of 8 bytes>
```

Every access must fit inside the buffer (`IndexError` otherwise), and a value
must fit its type (`ValueError`). A buffer passed to a `cfunc` or `extern`
parameter of type `buffer` is not copied: C writes it in place. The
[native interop guide](native-interop.md#buffers) has the details, and SPEC
§15.5 the full rules.

### Other processes: `proc_open` (0.7.0)

`proc_open(pid)` opens the memory of another process, or of the program
itself, and returns a `process`: `p.read(address, n)` returns a new `bytes`,
`p.write(address, data)` writes a `bytes` or buffer, and `p.close()` releases
the handle (`p.pid`, `p.closed`). Each read or write is all-or-nothing. Whether
a process may be opened is the OS's decision; the refusals are
`OSError: permission denied for process <pid>` and
`no process with id <pid>`. Shadowable, like `buffer`. The
[native interop guide](native-interop.md#other-processes) has an example and
the differences between Linux and Windows, and SPEC §15.6 the full rules.

### JSON: `json_text`, `json_parse` (0.7.0)

`json_text(value[, indent])` turns `None`, bools, numbers, text, lists, tuples
and maps into JSON text, byte for byte as Python's `json.dumps` writes it.
Without `indent` the result is one line; with `indent` (a number of spaces, or a
text used for each level) each item goes on its own line. A tuple becomes an
array, and a map keeps its insertion order. There are no named arguments, so
write `json_text(v, 2)`, not `indent=2`:

```python
user = {"name": "Ada", "langs": ["cstar", "C"], "admin": False, "id": 7}
print(json_text(user))
print(json_text([1, (2, 3)], 2))
print(json_text("café ☕"))
```

```text
{"name": "Ada", "langs": ["cstar", "C"], "admin": false, "id": 7}
[
  1,
  [
    2,
    3
  ]
]
"caf\u00e9 \u2615"
```

Things to know:

- Non-ASCII characters are written as `\uXXXX` escapes, as Python does by
  default, so the output is plain ASCII.
- Floats are written as Python's `repr`, which can differ from `print`: 1e15
  prints as `1e+15` but is written to JSON as `1000000000000000.0`. `nan`, `inf`
  and `-inf` become `NaN`, `Infinity` and `-Infinity`.
- Map keys may be text, `int`, `float`, `bool` or `None`; the others are written
  as strings (`{1: "a"}` → `{"1": "a"}`).
- Anything else raises `TypeError: Object of type <t> is not JSON serializable`
  (bytes, sets, class instances, …); a list or map that contains itself raises
  `ValueError: Circular reference detected`.

`json_parse(source)` reads JSON from a text or from UTF-8 bytes, as Python's
`json.loads` does: an object becomes a map (keys in document order), an array a
list, a string a text, a number with no fraction or exponent an `int` and any other
number a `float`; `true`, `false` and `null` become `True`, `False` and `None`.
Bad input raises `ValueError` with Python's message and position:

```python
data = json_parse("{\"name\": \"Ada\", \"langs\": [\"cstar\", \"C\"], \"id\": 7}")
print(data["name"], data["langs"][1], data["id"] + 1)
data["admin"] = True
print(json_text(data))
try:
    json_parse("[1, 2,]")
except ValueError as e:
    print(e)
```

```text
Ada C 8
{"name": "Ada", "langs": ["cstar", "C"], "id": 7, "admin": true}
ValueError: Expecting value: line 1 column 7 (char 6)
```

Things to know about `json_parse`:

- A key that appears twice keeps its first position and its last value.
- Integers must fit in 64 bits (`integer out of range: <digits>` otherwise); a
  number too large for a float becomes `inf`. `NaN`, `Infinity` and `-Infinity`
  are accepted, as in Python.
- Bytes must be UTF-8 (a leading UTF-8 BOM is skipped). A text that starts with
  a BOM raises `Unexpected UTF-8 BOM`, as in Python.
- A `\uD800`-style escape that is not part of a surrogate pair becomes U+FFFD,
  since cstar text is UTF-8.
- Nesting is limited to 10 000 levels, for both builtins.
- Both are shadowable, like `args`: a function or variable of your own named
  `json_text` or `json_parse` wins.

The full rules, including every error text, are in SPEC §5.11.11.

### TCP: `tcp_connect`, `tcp_listen` (0.7.0)

`tcp_connect(host, port[, timeout])` opens a TCP connection and returns a
`socket`; `tcp_listen(host, port[, backlog])` returns a `listener` whose
`accept()` waits for the next incoming connection and returns its socket. Port
`0` lets the OS pick a free port, which `l.port` gives back. Every call
blocks until it is done, like Python's `socket` module:

```python
srv = tcp_listen("127.0.0.1", 0)
c = tcp_connect("127.0.0.1", srv.port)
s = srv.accept()
c.send("hello")
print(s.recv(100))
s.send(b"bye")
c.shutdown()
print(s.recv(100))
print(c.recv(100), c.peer_port == srv.port)
c.close()
s.close()
srv.close()
try:
    tcp_connect("127.0.0.1", srv.port)
except OSError as e:
    print(str(e).replace(str(srv.port), "<port>"))
```

```text
b"hello"
b""
b"bye" True
OSError: cannot connect to 127.0.0.1:<port>: connection refused
```

| Socket | Does |
|---|---|
| `s.send(data)` | sends every byte of a text (as UTF-8), `bytes` or buffer |
| `s.recv(n)` | 1 to `n` bytes as soon as any arrive; `b""` when the other side has closed |
| `s.shutdown()` | stops sending (the other side then reads `b""`); receiving still works |
| `s.set_timeout(t)` | seconds for each later `send`/`recv`, or `None` to wait forever |
| `s.close()` | closes the connection (twice is fine) |
| `closed`, `timeout`, `local_host`, `local_port`, `peer_host`, `peer_port` | read-only attributes |

A listener has `accept()`, `set_timeout(t)` (it bounds `accept`), `close()`,
and `closed`, `timeout`, `host` and `port`.

Things to know:

- `host` is a name (`"localhost"`, `"example.com"`) or an IPv4 or IPv6 address
  (`"::1"`, no brackets). `tcp_connect` tries every address the name resolves
  to in turn. For `tcp_listen`, `""` means every IPv4 address and `"::"` every
  IPv6 address.
- `recv(n)` may return fewer than `n` bytes, so read in a loop until you have
  what you need, or until `b""`.
- `tcp_connect`'s `timeout` bounds the connection and then each call on the
  socket; a socket from `accept()` starts with no timeout.
- Every failure is an `OSError` whose text is the same on Linux and Windows:
  `cannot resolve host '<h>'`, `cannot connect to <host>:<port>: connection
  refused`, `cannot listen on <host>:<port>: address already in use`,
  `recv() timed out`, `send() failed: connection reset by peer`,
  `send() on a closed socket`. Python raises subclasses such as
  `ConnectionRefusedError` instead; cstar matches exception classes exactly, so
  catch `OSError`.
- Close what you no longer need. The collector closes an unreachable socket,
  but only when it runs.
- No UDP and no TLS yet. Both names are shadowable.

The full rules are in SPEC §5.11.12.

### Event loop: `after`, `every`, `run_loop`, `stop_loop` (0.7.0)

The event loop serves many sockets from one program without blocking, the way
Node.js does: you give sockets, listeners and timers callbacks, then
`run_loop()` calls them as things happen. It returns when nothing is left to
wait for, or when a callback calls `stop_loop()`.

```python
srv = tcp_listen("127.0.0.1", 0)

serve(s):
    echo(data):
        if data == b"":
            s.end()          // the client is done: close once all is sent
        else:
            s.write(data)
    s.on_data(echo)

srv.on_accept(serve)

c = tcp_connect("127.0.0.1", srv.port)
answer(data):
    if data == b"":
        c.close()
        srv.close()
    else:
        print(data)
c.on_data(answer)
c.write("hello")
c.shutdown()

ticks = [0]
tick():
    ticks[0] += 1
    if ticks[0] == 3:
        t.cancel()
t = every(0.01, tick)
after(0, tick)
run_loop()
print(ticks[0], t.active)
```

```text
b"hello"
3 False
```

| Call | Does |
|---|---|
| `after(seconds, fn)` | calls `fn()` once, `seconds` from now (`0`: at the next turn); returns a `timer` |
| `every(seconds, fn)` | calls `fn()` every `seconds` (more than 0) until cancelled; returns a `timer` |
| `run_loop()` | runs the callbacks until nothing is watched and no timer is active, or until `stop_loop()` |
| `stop_loop()` | makes `run_loop()` return after the current callback |
| `l.on_accept(fn)` | `fn(socket)` for each incoming connection |
| `s.on_data(fn)` | `fn(data)` with up to 64 KiB as it arrives, then once `fn(b"")` at the end |
| `s.on_error(fn)` | `fn(exc)` with the `OSError` when the loop's reading or writing fails (the socket is already closed) |
| `s.write(data)` | sends at once what the OS takes and queues the rest for the loop; never waits |
| `s.end()` | closes the socket once its queue is sent |
| `s.pending` | bytes still queued by `write()` |
| `t.cancel()`, `t.active`, `t.seconds` | a timer's method and attributes |

Things to know:

- Passing `None` to an `on_…` method stops watching. A watched socket, its
  callbacks and an active timer stay alive while the loop runs, even when
  nothing else refers to them; `close()` drops all of it.
- While a socket is watched for data, `recv()` on it is an `OSError`; the same
  for `accept()` on a listener with `on_accept`, and for `send()` and
  `shutdown()` while `write()` data is queued. Mixing them would reorder or
  steal bytes.
- An exception a callback does not catch leaves `run_loop()`. Everything else
  stays watched, so `run_loop()` can be called again.
- Timers run in due order, ties in creation order. A timer made during a turn
  runs in a later turn, so `after(0, …)` never starves sockets.
- Linux waits with `epoll`, Windows with `WSAPoll`. One loop per program, on
  one thread. All four names are shadowable.

The full rules are in SPEC §5.11.13.

### HTTP server: `http_app` (0.7.0)

`http_app()` makes an HTTP/1.1 server on the event loop, in the spirit of
Flask: you add routes that call your functions, and what a function returns
is the response.

```python
app = http_app()

hello(req):
    return "<h1>Hello, " + req.params["name"] + "</h1>"

add(req):
    d = req.json()
    return {"sum": d["a"] + d["b"]}

app.route("GET", "/hello/<name>", hello)
app.route("POST", "/add", add)
app.listen("127.0.0.1", 0)

c = tcp_connect("127.0.0.1", app.port)
got = [b""]
answer(data):
    if data == b"":
        c.close()
        app.close()
    else:
        got[0] += data
c.on_data(answer)
c.write("GET /hello/ada HTTP/1.1\r\n\r\n")
c.write("POST /add HTTP/1.1\r\nContent-Length: 16\r\n\r\n{\"a\": 2, \"b\": 3}")
c.write("GET /nowhere HTTP/1.1\r\nConnection: close\r\n\r\n")
run_loop()
print(decode(got[0]).replace("\r\n", "\n"))
```

```text
HTTP/1.1 200 OK
Content-Type: text/html; charset=utf-8
Content-Length: 19

<h1>Hello, ada</h1>HTTP/1.1 200 OK
Content-Type: application/json
Content-Length: 10

{"sum": 5}HTTP/1.1 404 Not Found
Content-Type: text/plain; charset=utf-8
Content-Length: 9
Connection: close

Not Found
```

The three requests went out on one connection without waiting, so their
replies come back in order, one after another; only the last asked to close.

| Call | Does |
|---|---|
| `http_app()` | a new app, not listening yet |
| `app.route(method, pattern, fn)` | `fn(req)` answers `method` requests whose path matches `pattern`: `/users/<id>` (one segment), `/files/<path:rest>` (the rest of the path). The first matching route wins |
| `app.static(prefix, folder)` | serves the files of `folder` under the URL path `prefix` (GET and HEAD), below |
| `app.listen(host, port[, backlog])` | starts listening, with `tcp_listen`'s rules; `app.host` and `app.port` tell where |
| `app.close()` | stops listening; connections close once their reply is sent |
| `req.method`, `req.path`, `req.params`, `req.query`, `req.headers`, `req.body` | the request: the path decoded and without the query, maps of text (header names lower-case), the body as bytes |
| `req.text()`, `req.json()` | the body as text, or parsed as JSON |
| `req.remote_host`, `req.remote_port` | the client's address |

What a handler returns:

| Return | Response |
|---|---|
| text | 200, `text/html; charset=utf-8` |
| bytes or buffer | 200, `application/octet-stream` |
| map or list | 200, JSON (`json_text`) |
| `None` | 204, no body |
| `(body, status)`, `(body, status, headers)` | that status (200 to 599) and extra headers (a map of text) |

Things to know:

- A path no route matches gets 404; a path that matches with another method
  gets 405 and an `Allow` header. A `GET` route also answers `HEAD`.
- A handler that raises, or returns anything else, gets a 500. Its error is
  printed on stderr as an uncaught error would be, and the server goes on.
- Connections stay open between requests (keep-alive), and requests sent
  without waiting are answered in order. Bodies need `Content-Length`;
  chunked requests get 501. Malformed requests get 400, oversized ones 413
  or 431, and are closed.
- Handlers run inside `run_loop()` like any callback, one at a time, so
  timers and sockets work alongside. There are no decorators, no streaming,
  no cookies or sessions and no TLS. The name is shadowable.

Static files: `app.static("/assets", "public")` serves `public/style.css`
at `/assets/style.css`, and `app.static("/", "site")` a whole site:

- `Content-Type` comes from the extension (`.html`, `.css`, `.js`, `.png`,
  `.svg`, `.woff2`, … — the table is in SPEC §5.11.14; anything else is
  `application/octet-stream`).
- A folder asked with a trailing `/` gets its `index.html`; without the
  `/` it gets a 301 to the slashed URL.
- Every file is sent with `Last-Modified`, and a browser asking
  `If-Modified-Since` gets 304 when the file has not changed.
- Nothing outside the folder is reachable: `..`, names starting with `.`,
  `\`, `:` and links leading out of the folder give 404; a file the OS
  will not let the program read gives 403.
- Routes are tried first, then the mount with the longest prefix; other
  methods than GET and HEAD get 405. A file is read whole to be sent; there
  are no `Range` requests or folder listings.

The full rules are in SPEC §5.11.14.

### SIMD vectors (five: `fvec`, `ivec`, and friends)

First-class fixed-length vector types with guaranteed SIMD lanes
([internals](../internals/runtime.md#heap-objects)); they follow the
original-fifteen rules (call-only, no named arguments).

| Call | Result |
|---|---|
| `fvec(iterable)` | an `fvec` of `float64` lanes from any iterable of numbers (`bool` counts as `0.0`/`1.0`); non-number element → `TypeError: fvec() elements must be numbers, got <t>` |
| `ivec(iterable)` | an `ivec` of `int64` lanes; strictly `int`/`bool` elements — `ivec([1.0])` raises `TypeError: ivec() elements must be ints, got float` |
| `fvec_fill(n, v)` | `n` copies of the numeric scalar `v` as an `fvec` (`n` must be a non-negative `int`) |
| `ivec_fill(n, v)` | `n` copies of the `int`/`bool` scalar `v` as an `ivec` |
| `dot(a, b)` | inner product as a scalar: `float` for two `fvec`, `int` (wrapping) for two `ivec`; a length or type mismatch raises before any lane is read |

Operators on vectors are elementwise and keep the scalar operators' exact
per-element semantics: `+ - *` (and the compound forms) take another
vector of the same type or a scalar — `int`/`float` for `fvec` (not
`bool`), `int`/`bool` for `ivec`; `/` behaves like the scalar operator
(float zero-divisor and int `MIN / -1` edges included); `%` is for `ivec`
only — on an `fvec` it is a `TypeError`, like float `%`
(`unsupported operand types for %: fvec and float`).
Operands must have equal length — `ValueError: fvec length mismatch` —
and mixing `fvec` with `ivec` is a `TypeError`. Indexing, assignment
(`v[i] = …`), iteration, `==` (one `bool` for the whole vector), `len()`,
`type()`, `sum`/`min`/`max` and `str` all work as for lists; unlike
lists, vectors are **unhashable**, and slicing raises
`TypeError: 'fvec' object does not support slicing` (likewise `ivec`).
`sum(v)` over an `fvec` accumulates in vector-lane order — for values
that are not exactly representable sums, its last bits may differ from a
sequential loop (`dot` likewise may fuse a multiply-add); integer
reductions wrap, so their results are order-independent.

### Python-parity (43)

| Group | Names |
|---|---|
| Numbers | `abs divmod pow round sum min max hex bin oct` |
| Conversion / construction | `list tuple dict bytes chr ord format repr ascii` |
| Iteration | `iter next enumerate zip map filter reversed sorted all any` |
| Reflection | `isinstance callable getattr setattr hasattr delattr id hash dir vars locals globals` |
| Files | `open` (plus the file methods below) |
| Other | `slice` |

```python
by_len(s):
    return len(s)

words = ["pear", "fig", "banana"]
print(sorted(words, key=by_len), sorted(words, reverse=True))
print(max(words, key=by_len), min(3, 1, 2), sum([1, 2, 3], 10))
print(enumerate(["a", "b"], start=1), zip([1, 2], "ab"))
print(any([0, 1]), all([]), abs(-3), round(2.5), round(3.14159, 2), divmod(-7, 2))
print(hex(255), bin(5), oct(8), chr(65), ord("A"), repr("it"))
print(format(3.14159, ".2f"), format(42, ">8"), format(255, "08b"))
print(isinstance(5, int), isinstance("x", "int"), callable(by_len), len(dict(a=1, b=2)))
print(list(reversed([1, 2, 3])), tuple([1, 2]), list("ab"), map(by_len, words), filter(by_len, ["", "x"]))
it = iter([10, 20])
print(next(it), next(it), next(it, "done"))
```

Output:

```text
[fig, pear, banana] [pear, fig, banana]
banana 1 16
[(1, a), (2, b)] [(1, a), (2, b)]
True True 3 2 3.14 (-3, -1)
0xff 0b101 0o10 A 65 'it'
3.14       42 11111111
True False True 2
[3, 2, 1] (1, 2) [a, b] [4, 3, 6] [x]
10 20 done
```

Things this output shows:

* `enumerate`, `zip`, `map`, `filter` and `reversed` are **eager** — they return
  plain lists, so they print as lists and can be indexed and re-iterated.
* `round(2.5)` is `2` (half-even, like Python). `divmod(-7, 2)` is
  `(-3, -1)`:
  `/` and `%` truncate (C semantics), so `divmod` does too — Python gives
  `(-4, 1)`.
* `isinstance` matches the **exact** type (no subclassing), and also accepts a
  type-name string. A bare builtin type name (`int`, `text`, …) in `classinfo`
  is rewritten at compile time.
* `sum` of `text` with a `text` start concatenates (Python refuses).

### Reflection and attributes

```python
class P:
    __init__(self):
        self.x = 1
p = P()
setattr(p, "y", 2)
print(getattr(p, "x"), getattr(p, "z", "none"), hasattr(p, "y"), dir(p))
n = 5
show():
    local_v = 1
    print(locals())
show()
print(globals()["n"])
t0 = clock()
print(time() > 1000000000, clock() >= t0)
print(bytes(3), bytes([104, 105]), bytes("hi", "utf-8"), ascii("é"), id(1) == id(1))
print(slice(1, 5), pow(2, 10), pow(2, 10, 1000), hash("a") == hash("a"))
```

Output:

```text
1 none True [__init__, x, y]
{local_v: 1}
5
True True
b"\x00\x00\x00" b"hi" b"hi" '\xe9' True
(1, 5, None) 1024 24 True
```

`globals()`, `locals()`, `vars()` and `dir()` build their name tables **at
the call site** at compile time — nothing introspects live frames at run time.
`dir()` with no argument always lists the globals. `slice()` returns an inert
`(start, stop, step)` tuple; use `xs[a:b:c]` to actually slice.

### Files

`open(path, mode="r")` supports modes `r`, `w`, `a` with an optional `t` or
`b` (`x` is rejected) and UTF-8 only. `type(f)` is `"file"`; `f.name` and
`f.closed`
are readable attributes. A file is iterable by line, and `next(f)` reads one
line (raising `StopIteration` at end of file).

| Method | Behaviour |
|---|---|
| `read()` / `read(n)` | whole rest / up to `n` characters (bytes in binary mode) |
| `readline()` | one line **including** its newline; empty `text` at end of file |
| `readlines()` | list of remaining lines |
| `write(s)` / `writelines(items)` | write text (bytes in binary mode) |
| `seek(…)` / `tell()` | reposition / current offset |
| `flush()` / `close()` | flush / close (idempotent) |

```python
f = open("scan.log", "w")
f.write("host1 up\n")
f.writelines(["host2 down\n", "host3 up\n"])
f.close()
for line in open("scan.log"):
    print(line.strip())
f = open("scan.log")
print(f.readline().strip(), len(f.readlines()))
f.close()
try:
    open("missing.log")
except FileNotFoundError as e:
    print(e)
```

Output:

```text
host1 up
host2 down
host3 up
host1 up 2
FileNotFoundError: [Errno 2] No such file or directory: 'missing.log'
```

Network access is exactly the three builtins above (`http_get`/`http_post`);
there is no process or environment access — files are the only other I/O
besides `print` and `input`.

## Methods on builtin values

Called as `obj.name(args)`. Arguments are **positional only** (a named
argument is a runtime error `method arguments must be positional`); mutating
methods
return `None`. Unknown methods raise `'<t>' object has no method '<m>'`. These
are the complete sets (SPEC §5.10):

| Type | Methods |
|---|---|
| `list` | `append(v)`, `pop([i[, default]])`, `insert(i, v)`, `index(v)`, `remove(v)`, `reverse()`, `clear()` |
| `map` | `get(k[, default])`, `keys()`, `values()`, `items()`, `pop(k[, default])`, `clear()` |
| `set` | `add(v)`, `remove(v)`, `discard(v)`, `pop()`, `clear()` |
| `text` | `upper()`, `lower()` (ASCII letters only), `split(sep)`, `join(iterable)`, `find(needle)`, `replace(old, new)`, `strip()`, `starts_with(p)`, `ends_with(p)` |
| `bytes` | `decode()` |
| `buffer` | `read(offset, n)`, `write(offset, data)`, `read_T(offset)`, `write_T(offset, v)` for `T` in `u8 i8 u16 i16 u32 i32 u64 i64 f32 f64`, the same with `_be` for the multi-byte types, `ptr()` (SPEC §15.5) |
| `file` | the table above |
| `socket` | `send(data)`, `recv(n)`, `shutdown()`, `set_timeout(t)`, `close()` (SPEC §5.11.12); `on_data(fn)`, `on_error(fn)`, `write(data)`, `end()` (SPEC §5.11.13) |
| `listener` | `accept()`, `set_timeout(t)`, `close()` (SPEC §5.11.12); `on_accept(fn)` (SPEC §5.11.13) |
| `timer` | `cancel()` (SPEC §5.11.13) |
| `app` | `route(method, pattern, fn)`, `listen(host, port[, backlog])`, `close()` (SPEC §5.11.14) |
| `request` | `text()`, `json()` (SPEC §5.11.14) |

`keys()`, `values()` and `items()` return fresh **lists** (snapshots, not
views).
User-class methods are separate: they accept named arguments (SPEC §5.12).

## Exception classes

Twelve classes exist at program start and are readable as values:
`Exception`, `RuntimeError`, `TypeError`, `ValueError`, `NameError`,
`ZeroDivisionError`, `IndexError`, `KeyError`, `AttributeError`, and — added
with the Python-parity builtins — `StopIteration` (`next()` exhausted),
`FileNotFoundError` and `OSError` (file, process and network failures). Calling one builds an
instance: `RuntimeError("why")`. Instances have `.type` and `.message`. See
the [tour](language-tour.md#13-exceptions).

## Stubs and unavailable names

* **Always-failing stubs** — reserved so Python code fails clearly rather than
  silently: `super property classmethod staticmethod issubclass breakpoint help
  memoryview object`. Arguments are evaluated, then the call raises
  `RuntimeError` with its reason (e.g. `super() is not supported: classes have
  no inheritance`).
* **Rejected at compile time**: `eval`, `exec`, `compile`. cstar compiles
  ahead of time and ships no interpreter, so
  `'eval' is not available in cstar: programs are compiled ahead of time and
  the runtime never compiles source`.
* **Not implemented, deferred**: `bytearray`, `complex`, `frozenset`.

## Deviations from Python at a glance

The full numbered list is SPEC §5.11.5. The ones that bite:

| Python | cstar |
|---|---|
| `divmod(-7, 2)` → `(-4, 1)` | `divmod(-7, 2)` → `(-3, -1)` — truncating |
| `zip`/`map`/`filter`/`enumerate`/`reversed` are lazy | eager lists |
| ordering lists/tuples (`max([1,2],[3])`, `sorted([[2],[1]])`) | runtime error unless you pass a scalar `key=` |
| `isinstance(True, int)` → `True` | `isinstance(True, int)` → `False` — exact match, no subclassing |
| `sum(["a"], "")` raises | `sum(["a"], "")` concatenates |
| `bytes` repr `b'…'` | `b"…"` |
| `eval`/`exec` work | compile-time error |
| `f = sorted` | compile-time error (builtins are not values) |
