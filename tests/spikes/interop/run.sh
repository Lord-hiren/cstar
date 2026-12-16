#!/usr/bin/env bash
# tests/spikes/interop/run.sh — build and run the native-interop prototypes
# (plan 11-01; SPEC §15). Not part of `make test`: these are design evidence.
#
#   bash tests/spikes/interop/run.sh        # from the repo root, after `make`
#
# Linux: each prototype is built with the driver's flags plus
# -Wall -Wextra -Werror, linked against build/cstar_rt.o, run, and its stdout
# diffed against <name>.expected (pids and addresses masked). gc_stress is
# also built with its root removed and must then FAIL (the check can tell).
# Windows: every prototype is cross-built with llvm-mingw (-Werror) against
# runtime/cstar_rt.c; running them needs Windows (CI or the Windows PC).
set -u
cd "$(dirname "$0")/../../.."
here=tests/spikes/interop
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

CC=${CC:-clang}
WINCC=${WINCC:-$HOME/toolchains/llvm-mingw/bin/x86_64-w64-mingw32-clang}
FLAGS=(-std=c11 -O3 -march=native -Wall -Wextra -Werror -Iruntime)
PROTOS=(c_function extern_call buffer procmem gc_stress)

pass=0
fail=0
ok() { printf 'PASS  %s\n' "$1"; pass=$((pass + 1)); }
ko() { printf 'FAIL  %s\n' "$1"; fail=$((fail + 1)); }

[ -f build/cstar_rt.o ] || { echo "build/cstar_rt.o missing: run make first" >&2; exit 2; }

mask() { sed -E 's/(process|id) [1-9][0-9]{2,}/\1 PID/g; s/0x[0-9a-f]{5,}/0xADDR/g'; }

for p in "${PROTOS[@]}"; do
  if ! "$CC" "${FLAGS[@]}" -o "$out/$p" "$here/$p.c" build/cstar_rt.o -lm -lcurl \
      2>"$out/$p.cc"; then
    ko "linux build $p"; sed 's/^/      /' "$out/$p.cc"; continue
  fi
  "$out/$p" </dev/null >"$out/$p.raw" 2>"$out/$p.err"
  code=$?
  mask <"$out/$p.raw" >"$out/$p.got"
  if [ "$code" -eq 0 ] && [ ! -s "$out/$p.err" ] &&
     diff -u "$here/$p.expected" "$out/$p.got" >"$out/$p.diff"; then
    ok "linux run   $p"
  else
    ko "linux run   $p (exit $code)"
    sed 's/^/      /' "$out/$p.diff" "$out/$p.err"
  fi
done

# Mutation: without the root, the in-call collection must lose the argument.
if "$CC" "${FLAGS[@]}" -DPROTO_UNROOTED -o "$out/gc_mut" "$here/gc_stress.c" \
    build/cstar_rt.o -lm -lcurl 2>"$out/gc_mut.cc"; then
  if "$out/gc_mut" >"$out/gc_mut.out" 2>&1; then
    ko "mutation    gc_stress without the root still passes"
  else
    ok "mutation    gc_stress without the root fails ($(head -1 "$out/gc_mut.out"))"
  fi
else
  ko "mutation    gc_stress build"; sed 's/^/      /' "$out/gc_mut.cc"
fi

# Windows: build only.
if [ -x "$WINCC" ]; then
  if "$WINCC" -std=c11 -O2 -Wall -Wextra -Werror -c -o "$out/cstar_rt_win.o" \
      runtime/cstar_rt.c 2>"$out/rt.cc"; then
    for p in "${PROTOS[@]}"; do
      if "$WINCC" -std=c11 -O2 -Wall -Wextra -Werror -Iruntime -o "$out/$p.exe" \
          "$here/$p.c" "$out/cstar_rt_win.o" -lwinhttp -lshell32 2>"$out/$p.wcc"; then
        ok "windows build $p.exe"
      else
        ko "windows build $p.exe"; sed 's/^/      /' "$out/$p.wcc"
      fi
    done
  else
    ko "windows build runtime"; sed 's/^/      /' "$out/rt.cc"
  fi
else
  printf 'SKIP  windows builds (no llvm-mingw at %s)\n' "$WINCC"
fi

printf '\n%d passed, %d failed\n' "$pass" "$fail"
[ "$fail" -eq 0 ]
