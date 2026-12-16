# Native-interop prototypes (plan 11-01)

These C programs are the evidence behind [SPEC §15](../../../SPEC.md#15-native-interop-v05). Each is
written by hand in the shape the code generator will emit for one mechanism: `cs_value` arguments
are converted to C values, the C code or a typed function pointer is called, and the result is
converted back. Each prototype links against the real runtime (`build/cstar_rt.o`). They are **not
part of `make test`** and not product code. Phases 12–14 replace them with compiler and runtime
support, and with regression cases in `tests/cases/`.

```bash
make                                   # build/cstar_rt.o
bash tests/spikes/interop/run.sh       # Linux: build + run + diff; Windows: cross-build only
```

| Prototype | What it proves | SPEC |
|---|---|---|
| `c_function.c` | A C body called through a wrapper. It covers the `int`/`i32`/`float`/`text`/`bytes` conversions, the range, type and NUL errors (arguments checked left to right before any copy), and a text that is a slice with no terminator. A `-> text` result is copied, then validated as UTF-8; `NULL` gives `None`. `cstar_raise` raises from C at the call's line. | §15.2, §15.3 |
| `extern_call.c` | Library candidates per OS. `dlopen`/`LoadLibraryExW` runs lazily and a typed pointer is resolved on first call. It covers `as` renames and the missing-library and missing-symbol errors; a failed load is retried at the next call. A 1 M-call loop runs through the cached pointer. | §15.4 |
| `buffer.c` | A non-moving GC block (an `ivec` stands in for the Phase 14 heap kind). It covers little- and big-endian typed reads and writes and the bounds and value errors. C writes in place, the pointer is unchanged after a collection, and `bytes(b)` is a copy. | §15.5 |
| `procmem.c` | `proc_open` → read → write → close against a forked child: `process_vm_readv`/`process_vm_writev` on Linux, `OpenProcess` and `Read`/`WriteProcessMemory` on Windows. It covers an unmapped address, a read-only page, a closed handle, a process that is gone, and permission refused for an unprivileged process. | §15.6 |
| `gc_stress.c` | A full collection forced *inside* a native call, followed by reuse of blocks of the same size, loses none of the 2000 calls' arguments. A mutation build (`-DPROTO_UNROOTED`) leaves one argument unrooted and must fail, so the check can tell the difference. | §15.7 |

Output that depends on the run (pids, addresses) is masked by `run.sh` (`PID`, `0xADDR`).

**Windows:** every prototype cross-builds warning-free with llvm-mingw (`-Werror`). Running them
waits for Windows (CI or the Windows PC). Windows output is expected to differ from the
`.expected` files only where SPEC §15 says the OSes differ:
- the library candidates (`ucrtbase.dll`);
- `procmem` opens its own process (no `fork`);
- `WriteProcessMemory` may succeed on a read-only page that Linux refuses.
