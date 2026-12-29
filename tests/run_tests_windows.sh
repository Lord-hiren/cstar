#!/usr/bin/env bash
# tests/run_tests_windows.sh — the case suite through the native Windows driver.
#
# Runs in either of two places, and finds out which by itself:
#   * WSL, in a checkout under /mnt/<drive> so Windows sees the same files
#     (`make test-windows` builds the SDK and runs this);
#   * Git Bash on Windows itself (MINGW/MSYS, as on GitHub's Windows runners):
#     `bash tests/run_tests_windows.sh` with a built build-win/sdk.
# Every
# tests/cases/<name>.cst goes through the SDK's `build-win/sdk/bin/cstar.exe
# run` as a real Windows process, with the sidecar rules of tests/run_tests.sh:
#   * <name>.out  — exact byte match of stdout;
#   * <name>.err  — every line a substring of stderr; absent: stderr empty;
#   * <name>.exit — expected exit code (default 0); stdin is <name>.in or empty;
# plus: stderr never contains a CR byte. A cstar.exe that runs for more than
# $CSTAR_LIMIT seconds is ended and its check fails, so a program that never
# ends has a name in the results. Before the cases it builds the extern
# test library tests/cases/lib/ffi/cstest.dll with the SDK's clang.exe
# (tests/ffi/build.sh --dll); a failed build stops the run (exit 1). Then
# end-to-end checks of the Windows run path: a cache hit with the compiler
# gone, a cache-less run that leaves %TEMP% empty, `build` + the .exe run
# directly, an uncaught error's exit code, a %TEMP% path with non-ASCII
# characters, the HTTP builtins (WinHTTP) against the local echo server of
# run_tests.sh's http_local check, TCP (Winsock) against Python's socket
# module (tcp_winsock, run_tests.sh's tcp_python), the event loop (WSAPoll)
# against 50 Python clients (loop_winsock, loop_python), the HTTP server and its
# static files against Python's http.client (http_winsock, http_python), packages
# (pkg_*, tests/pkg/run.sh), background programs
# (pm_win_*, tests/pm/run_windows.sh), the time of a refused ::1
# connect and of the `localhost` fallback to 127.0.0.1 (tcp_localhost_win,
# printed in the end-to-end summary line), args()/env() with non-ASCII arguments and
# variables (the argenv check), the missing-compiler message, and extern on
# Windows (tests/winext/: extern_dll_search — the program's folder and
# System32 only, never the current folder or PATH; extern_retry_win;
# extern_cache_win); another process's memory (tests/procmem/: procmem_other_win,
# procmem_denied_win — the System process, pid 4 — and procmem_gone_win); and, for information, a throw/catch timing (next to
# Linux when a Linux build/cstar is there, i.e. from WSL).
#
# The C compiler is the SDK's own (build-win/sdk/toolchain: llvm-mingw's clang,
# found by cstar.exe next to itself — SPEC §10). The Windows PATH holds only
# Windows' own folders, so no other compiler can be picked up. From WSL the
# environment reaches the Windows processes through WSLENV; in Git Bash it is
# passed directly, with paths in Windows form. The argenv check sets its
# variables inside Windows in both places (tests/argenv/run_windows.ps1),
# because WSLENV drops empty values.
#
# A check that cannot run here (the HTTP or TCP check without Python) is reported as
# SKIP. Under CI (CI=true) a skip fails the run, so CI never passes by skipping.
#
# Usage: bash tests/run_tests_windows.sh [-j N]   (default 4 parallel cases)

set -u

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd "$script_dir/.." && pwd)"
cd "$repo_root" || exit 1

# Where are we? wsl: Linux under WSL, Windows reached through interop;
# native: Git Bash (MSYS2) on Windows itself.
case "$(uname -s)" in
  Linux)
    if grep -qiE 'microsoft|wsl' /proc/version 2>/dev/null; then
      mode=wsl
    else
      echo "error: this harness runs Windows programs: use WSL or Git Bash on Windows" >&2
      exit 2
    fi ;;
  MINGW* | MSYS* | CYGWIN*) mode=native ;;
  *) echo "error: unsupported system '$(uname -s)': use WSL or Git Bash on Windows" >&2
     exit 2 ;;
esac
if [ "$mode" = wsl ]; then
  case "$repo_root" in
    /mnt/[a-z]/*) ;;
    *) echo "error: run from a checkout under /mnt/<drive> (WSL), so Windows sees it" >&2
       exit 2 ;;
  esac
fi

jobs=4
while [ $# -gt 0 ]; do
  case "$1" in
    -j) jobs="${2:-4}"; shift 2 ;;
    -j*) jobs="${1#-j}"; shift ;;
    *) echo "usage: $0 [-j N]" >&2; exit 2 ;;
  esac
done

sdk="$repo_root/build-win/sdk"
for f in "$sdk/bin/cstar.exe" "$sdk/toolchain/bin/clang.exe"; do
  if [ ! -f "$f" ]; then
    echo "error: $f not found (from WSL: make test-windows; or make sdk first)" >&2
    exit 2
  fi
done

# winpath PATH — the Windows form of a path of this shell.
winpath() {
  if [ "$CSTAR_MODE" = native ]; then cygpath -w "$1"; else wslpath -w "$1"; fi
}

# Isolation: a private cache and %TEMP% for this run, on the Windows side.
run_root="$repo_root/build-win/test-run"
rm -rf "$run_root"
mkdir -p "$run_root/cache" "$run_root/tmp" "$run_root/out"
export CSTAR_MODE="$mode"
export CSTAR_WIN_EXE="$sdk/bin/cstar.exe"
export CSTAR_WIN_RUN="$run_root"
export CSTAR_LIMIT=120  # seconds; the slowest case takes a few
if [ "$mode" = wsl ]; then
  export WSLENV="PATH/l:XDG_CACHE_HOME/p:TEMP/p:TMP/p"
  windir="/mnt/c/Windows"
else
  windir="$(cygpath -u "${SYSTEMROOT:-C:\\Windows}")"
fi
export CSTAR_WIN_PATH="$windir/System32:$windir"
powershell="$windir/System32/WindowsPowerShell/v1.0/powershell.exe"

# Some cases write scratch files under /tmp, as on Linux. For a Windows program
# /tmp/x means \tmp\x on the current drive (SPEC §10: `/` is a separator), so
# that folder must exist on the checkout's drive. It is made here when
# missing, and removed at the end only if this run made it.
drive_tmp="$(winpath "$repo_root")"
drive_tmp="${drive_tmp:0:2}\\tmp"
if [ "$mode" = native ]; then tmp_dir="$(cygpath -u "$drive_tmp")"; else tmp_dir="$(wslpath -u "$drive_tmp")"; fi
made_tmp=""
if [ ! -d "$tmp_dir" ]; then
  mkdir -p "$tmp_dir" && made_tmp=1
fi
tcp_pid=""
cleanup() {
  [ -n "$tcp_pid" ] && kill "$tcp_pid" 2>/dev/null
  [ -d "$sdk/toolchain.hidden" ] && mv "$sdk/toolchain.hidden" "$sdk/toolchain"
  [ -n "$made_tmp" ] && rm -rf "$tmp_dir"
}
trap cleanup EXIT

# The extern test library, as Windows names it: tests/cases/lib/ffi/cstest.dll
# (the ext_ cases name "lib/ffi/libcstest.so", "lib/ffi/cstest.dll"), built
# with the SDK's own clang. Without it the ext cases cannot mean anything.
ffi_dir="$repo_root/tests/cases/lib/ffi"
if ! CC="$sdk/toolchain/bin/clang.exe" bash tests/ffi/build.sh --dll "$ffi_dir"; then
  echo "error: cannot build $ffi_dir/cstest.dll with the SDK's clang" >&2
  exit 1
fi

# win_cstar CACHE TEMP ARGS... — the SDK's cstar.exe with only Windows' own
# folders on PATH (so its bundled compiler is the only one there is) and the
# given cache and %TEMP%: from WSL as Linux paths (WSLENV translates them),
# in Git Bash as Windows paths. The time limit is /usr/bin/timeout, because
# Windows has a timeout.exe of its own; it exits with 124.
win_cstar() {
  local cache="$1" tmp="$2"
  shift 2
  if [ "$CSTAR_MODE" = native ]; then
    cache="$(cygpath -w "$cache")"
    tmp="$(cygpath -w "$tmp")"
  fi
  PATH="$CSTAR_WIN_PATH" XDG_CACHE_HOME="$cache" TEMP="$tmp" TMP="$tmp" \
    /usr/bin/timeout --foreground -k 5 "$CSTAR_LIMIT" "$CSTAR_WIN_EXE" "$@"
}
export -f win_cstar

# run_case SRC — one case; writes out/<name>.result ("PASS" or "FAIL" + detail).
run_case() {
  local src="$1" base name stdin_file out err actual expected detail line crs
  base="${src%.cst}"
  name="$(basename "$base")"
  out="$CSTAR_WIN_RUN/out/$name.stdout"
  err="$CSTAR_WIN_RUN/out/$name.stderr"
  stdin_file=/dev/null
  [ -f "$base.in" ] && stdin_file="$base.in"
  win_cstar "$CSTAR_WIN_RUN/cache" "$CSTAR_WIN_RUN/tmp" run "$src" \
    <"$stdin_file" >"$out" 2>"$err"
  actual=$?
  detail=""
  expected=0
  [ -f "$base.exit" ] && expected="$(tr -d '[:space:]' <"$base.exit")"
  if [ "$actual" -eq 124 ]; then
    detail+="  still running after $CSTAR_LIMIT s"$'\n'
    : >"$CSTAR_WIN_RUN/limit"
  elif [ "$actual" -ne "$expected" ]; then
    detail+="  exit code: expected $expected, got $actual"$'\n'
  fi
  if ! cmp -s "$base.out" "$out"; then
    detail+="  stdout mismatch (expected vs actual):"$'\n'
    detail+="$(diff -u "$base.out" "$out" | head -n 20 | sed 's/^/    /')"$'\n'
  fi
  if [ -f "$base.err" ]; then
    while IFS= read -r line || [ -n "$line" ]; do
      [ -z "$line" ] && continue
      if ! grep -F -q -- "$line" "$err"; then
        detail+="  stderr missing expected substring: $line"$'\n'
        detail+="$(head -n 10 "$err" | sed 's/^/    /')"$'\n'
      fi
    done <"$base.err"
  elif [ -s "$err" ]; then
    detail+="  unexpected stderr output:"$'\n'
    detail+="$(head -n 10 "$err" | sed 's/^/    /')"$'\n'
  fi
  crs="$(tr -cd '\r' <"$err" | wc -c)"
  [ "$crs" -ne 0 ] && detail+="  stderr contains $crs CR byte(s)"$'\n'
  if [ -n "$detail" ]; then
    printf 'FAIL %s\n%s' "$name" "$detail" >"$CSTAR_WIN_RUN/out/$name.result"
  else
    printf 'PASS %s\n' "$name" >"$CSTAR_WIN_RUN/out/$name.result"
  fi
}
export -f run_case

shopt -s nullglob
cases=(tests/cases/*.cst)
start=$SECONDS
# The first case compiles the runtime object into the cache; the rest share it.
run_case "${cases[0]}"
printf '%s\n' "${cases[@]:1}" | xargs -P "$jobs" -I{} bash -c 'run_case "$1"' _ {}
# The limit ends cstar.exe, not the program it started (SPEC §10: a child). That
# would keep a processor busy and its file locked, so it is ended by its place:
# with all cases done, nothing else runs from this run's folder.
if [ -e "$run_root/limit" ]; then
  "$powershell" -NoProfile -Command "Get-Process | Where-Object { \$_.Path -and \$_.Path.StartsWith('$(winpath "$run_root")\\', 'OrdinalIgnoreCase') } | Stop-Process -Force" </dev/null
fi

pass=0
fail=0
for src in "${cases[@]}"; do
  name="$(basename "${src%.cst}")"
  r="$run_root/out/$name.result"
  if [ -f "$r" ] && head -n1 "$r" | grep -q '^PASS'; then
    pass=$((pass + 1))
  else
    fail=$((fail + 1))
    if [ -f "$r" ]; then cat "$r"; else echo "FAIL $name (no result)"; fi
  fi
done
echo "cases: $pass passed, $fail failed ($((SECONDS - start)) s, -j $jobs)"

# ---- end-to-end checks of the Windows run path ---------------------------
e2e_pass=0
e2e_fail=0
e2e_skip=0
e2e_info=""  # measured times, appended to the end-to-end summary line
e2e() {  # e2e NAME DETAIL
  if [ -z "$2" ]; then
    e2e_pass=$((e2e_pass + 1))
    echo "PASS $1"
  else
    e2e_fail=$((e2e_fail + 1))
    printf 'FAIL %s\n%s' "$1" "$2"
  fi
}
e2e_skipped() {  # e2e_skipped NAME REASON — a check this machine cannot run
  e2e_skip=$((e2e_skip + 1))
  echo "SKIP $1 ($2)"
}
valid=tests/cases/arithmetic.cst
expected_out="${valid%.cst}.out"
# Paths handed to cstar.exe must mean something to Windows: relative ones
# (the working directory is translated); /mnt/... never is.
w="$run_root/e2e"
rw="build-win/test-run/e2e"
mkdir -p "$w"

# With the SDK's compiler hidden (and none on PATH): a program the suite
# cached still runs, and a new one gets the missing-compiler message, exit 1.
# cleanup() (the EXIT trap) puts the toolchain back whatever happens.
mv "$sdk/toolchain" "$sdk/toolchain.hidden"
d=""
win_cstar "$run_root/cache" "$run_root/tmp" run "$valid" >"$w/hit.out" 2>"$w/hit.err"
rc=$?
[ "$rc" -eq 0 ] || d+="  exit $rc"$'\n'
cmp -s "$expected_out" "$w/hit.out" || d+="  stdout differs from $expected_out"$'\n'
[ -s "$w/hit.err" ] && d+="  stderr: $(head -n 3 "$w/hit.err")"$'\n'
e2e cache_hit_without_compiler "$d"
d=""
printf '# %s\nprint("needs a compiler")\n' "$RANDOM$RANDOM" >"$w/nocc.cst"
win_cstar "$run_root/cache" "$run_root/tmp" run "$rw/nocc.cst" >"$w/nocc.out" 2>"$w/nocc.err"
rc=$?
[ "$rc" -eq 1 ] || d+="  exit $rc, expected 1"$'\n'
grep -q "'clang' was not found on PATH" "$w/nocc.err" ||
  d+="  stderr: $(head -n 3 "$w/nocc.err")"$'\n'
e2e missing_compiler_message "$d"
mv "$sdk/toolchain.hidden" "$sdk/toolchain"

# Cache-less: the cache dir is below a regular file, so nothing can be cached;
# the program is built in %TEMP%, run, and deleted with its folder.
d=""
: >"$w/not-a-dir"
mkdir -p "$w/tmp-cl"
win_cstar "$w/not-a-dir" "$w/tmp-cl" run "$valid" >"$w/cl.out" 2>"$w/cl.err"
rc=$?
[ "$rc" -eq 0 ] || d+="  exit $rc: $(head -n 3 "$w/cl.err")"$'\n'
cmp -s "$expected_out" "$w/cl.out" || d+="  stdout differs from $expected_out"$'\n'
left="$(ls -A "$w/tmp-cl")"
[ -z "$left" ] || d+="  left behind in %TEMP%: $left"$'\n'
e2e cacheless_leaves_temp_empty "$d"

# Runs that start at the same moment on a program that is not cached yet: all
# run it, though Windows does not replace the file of a running program
# (run_same_time of run_tests.sh; known issue 15).
d=""
mkdir -p "$w/same"
for round in 1 2 3 4; do
  printf 'print(%s)\n' "$round" >"$w/same/p.cst"
  same_pids=""
  for k in 1 2 3; do
    win_cstar "$w/same/cache" "$run_root/tmp" run "$rw/same/p.cst" \
      </dev/null >"$w/same/$k" 2>&1 &
    same_pids+=" $!"
  done
  # shellcheck disable=SC2086
  wait $same_pids
  for k in 1 2 3; do
    [ "$(cat "$w/same/$k")" = "$round" ] ||
      d+="  round $round: $(head -n 2 "$w/same/$k")"$'\n'
  done
done
left="$(ls "$w/same/cache/cstar" | grep '\.tmp')"
[ -z "$left" ] || d+="  left in the cache: $left"$'\n'
e2e run_same_time "$d"

# build: -o and the default <name>.exe, each run directly as a Windows program.
d=""
win_cstar "$run_root/cache" "$run_root/tmp" build "$valid" -o "$rw/built.exe" \
  >/dev/null 2>"$w/b.err" || d+="  build -o failed: $(head -n 3 "$w/b.err")"$'\n'
if [ -f "$w/built.exe" ]; then
  "$w/built.exe" >"$w/b.out" 2>&1
  rc=$?
  [ "$rc" -eq 0 ] || d+="  built.exe exit $rc"$'\n'
  cmp -s "$expected_out" "$w/b.out" || d+="  built.exe stdout differs"$'\n'
fi
(cd "$w" && win_cstar "$run_root/cache" "$run_root/tmp" build \
  "../../../$valid" >/dev/null 2>"$w/bd.err") ||
  d+="  default build failed: $(head -n 3 "$w/bd.err")"$'\n'
if [ -f "$w/arithmetic.exe" ]; then
  "$w/arithmetic.exe" >"$w/bd.out" 2>&1
  cmp -s "$expected_out" "$w/bd.out" || d+="  arithmetic.exe stdout differs"$'\n'
else
  d+="  default output arithmetic.exe not written"$'\n'
fi
e2e build_exe_runs_directly "$d"

# An uncaught runtime error: `file:line: runtime error: …` on stderr, exit 1.
d=""
printf 'x = [1, 2]\nprint(x[5])\n' >"$w/boom.cst"
(cd "$w" && win_cstar "$run_root/cache" "$run_root/tmp" run boom.cst \
  >"$w/boom.out" 2>"$w/boom.err")
rc=$?
[ "$rc" -eq 1 ] || d+="  exit $rc, expected 1"$'\n'
grep -q '^boom.cst:2: runtime error: ' "$w/boom.err" ||
  d+="  stderr: $(head -n 3 "$w/boom.err")"$'\n'
e2e uncaught_error_exit_1 "$d"

# %TEMP% with non-ASCII characters: gen.c and the runtime are written there.
d=""
utmp="$w/tëmp-ünï"
mkdir -p "$utmp"
printf '# %s\nprint("ok", 1 + 1)\n' "$RANDOM$RANDOM" >"$w/fresh.cst"
(cd "$w" && win_cstar "$run_root/cache" "$utmp" run fresh.cst >"$w/u.out" \
  2>"$w/u.err")
rc=$?
[ "$rc" -eq 0 ] || d+="  exit $rc: $(head -n 3 "$w/u.err")"$'\n'
[ "$(cat "$w/u.out")" = "ok 2" ] || d+="  stdout: $(cat "$w/u.out")"$'\n'
left="$(ls -A "$utmp")"
[ -z "$left" ] || d+="  left behind: $left"$'\n'
e2e non_ascii_temp "$d"

# HTTP (WinHTTP): the http_local check of run_tests.sh through cstar.exe —
# the server on 127.0.0.1 (in WSL, reachable from Windows, or on Windows
# itself), the client a Windows program, the output the same
# tests/http/expected.out as Linux. Python is python3 or python, whichever
# really runs (Windows has a python3 alias that only opens the Store).
d=""
py=""
for c in python3 python; do
  if command -v "$c" >/dev/null 2>&1 && "$c" -c 'import sys' >/dev/null 2>&1; then
    py="$c"
    break
  fi
done
if [ -z "$py" ]; then
  e2e_skipped http_local_winhttp "no Python on this machine"
else
  "$py" -u tests/http/echo_server.py >"$w/http.port" 2>"$w/http.srv" &
  http_pid=$!
  http_port=""
  for _ in $(seq 1 100); do
    http_port="$(sed -n 's/^PORT //p' "$w/http.port" 2>/dev/null)"
    [ -n "$http_port" ] && break
    kill -0 "$http_pid" 2>/dev/null || break
    sleep 0.05
  done
  if [ -n "$http_port" ]; then
    sed "s|@BASE@|http://127.0.0.1:$http_port|" tests/http/client.cst.in \
      >"$w/http_client.cst"
    printf 'stdin data must not be sent\n' |
      win_cstar "$run_root/cache" "$run_root/tmp" run "$rw/http_client.cst" \
        >"$w/http.out" 2>"$w/http.err"
    rc=$?
    [ "$rc" -eq 0 ] || d+="  exit $rc: $(head -n 3 "$w/http.err")"$'\n'
    cmp -s tests/http/expected.out "$w/http.out" ||
      d+="$(diff -u tests/http/expected.out "$w/http.out" | head -n 20 | sed 's/^/    /')"$'\n'
  else
    d+="  the echo server did not start: $(head -n 3 "$w/http.srv")"$'\n'
  fi
  kill "$http_pid" 2>/dev/null
  wait "$http_pid" 2>/dev/null
  e2e http_local_winhttp "$d"
fi

# TCP (Winsock, SPEC §5.11.12): the tcp_python check of run_tests.sh through
# cstar.exe — 4 MiB each way on 127.0.0.1 between a Windows cstar program and
# Python's socket module (tests/tcp/peer.py): the cstar client against a
# Python echo server, then a Python client against the cstar echo server
# (tests/tcp/server.cst writes its port to a file, given in Windows form).
# Every side gives up after 20 seconds, so nothing here can hang.
d=""
if [ -z "$py" ]; then
  e2e_skipped tcp_winsock "no Python on this machine"
else
  "$py" -u tests/tcp/peer.py server >"$w/tcp.py.out" 2>"$w/tcp.py.err" &
  tcp_pid=$!
  tcp_port=""
  for _ in $(seq 1 100); do
    tcp_port="$(sed -n 's/^PORT //p' "$w/tcp.py.out" 2>/dev/null | tr -d '\r')"
    [ -n "$tcp_port" ] && break
    kill -0 "$tcp_pid" 2>/dev/null || break
    sleep 0.05
  done
  if [ -n "$tcp_port" ]; then
    win_cstar "$run_root/cache" "$run_root/tmp" run tests/tcp/client.cst "$tcp_port" \
      >"$w/tcp.c.out" 2>"$w/tcp.c.err"
    rc=$?
    wait "$tcp_pid" 2>/dev/null
    [ "$rc" -eq 0 ] || d+="  cstar client: exit $rc"$'\n'
    [ "$(cat "$w/tcp.c.out")" = "cstar client 4194304 True" ] ||
      d+="  cstar client printed: $(head -n 3 "$w/tcp.c.out")"$'\n'
    [ -s "$w/tcp.c.err" ] && d+="  cstar client stderr: $(head -n 3 "$w/tcp.c.err")"$'\n'
    tr -d '\r' <"$w/tcp.py.out" | grep -qx 'python server 4194304' ||
      d+="  python server: $(tail -n 3 "$w/tcp.py.out" "$w/tcp.py.err")"$'\n'
  else
    kill "$tcp_pid" 2>/dev/null
    wait "$tcp_pid" 2>/dev/null
    d+="  the Python server did not start: $(head -n 3 "$w/tcp.py.err")"$'\n'
  fi
  rm -f "$w/tcp.port"
  win_cstar "$run_root/cache" "$run_root/tmp" run tests/tcp/server.cst "$(winpath "$w/tcp.port")" \
    >"$w/tcp.s.out" 2>"$w/tcp.s.err" &
  tcp_pid=$!
  tcp_port=""
  for _ in $(seq 1 600); do  # the first run of server.cst compiles it
    tcp_port="$(head -n 1 "$w/tcp.port" 2>/dev/null | tr -d '\r')"
    [ -n "$tcp_port" ] && break
    kill -0 "$tcp_pid" 2>/dev/null || break
    sleep 0.05
  done
  if [ -n "$tcp_port" ]; then
    py_out="$("$py" tests/tcp/peer.py client "$tcp_port" 2>&1 | tr -d '\r')"
    [ "$py_out" = "python client 4194304 True" ] ||
      d+="  python client printed: $(printf '%s\n' "$py_out" | tail -n 3)"$'\n'
    wait "$tcp_pid"
    rc=$?
    [ "$rc" -eq 0 ] || d+="  cstar server: exit $rc"$'\n'
    [ "$(cat "$w/tcp.s.out")" = "cstar server 4194304" ] ||
      d+="  cstar server printed: $(head -n 3 "$w/tcp.s.out")"$'\n'
    [ -s "$w/tcp.s.err" ] && d+="  cstar server stderr: $(head -n 3 "$w/tcp.s.err")"$'\n'
  else
    kill "$tcp_pid" 2>/dev/null
    wait "$tcp_pid" 2>/dev/null
    d+="  the cstar server did not start: $(head -n 3 "$w/tcp.s.err")"$'\n'
  fi
  tcp_pid=""
  e2e tcp_winsock "$d"
fi

# The event loop (WSAPoll, SPEC §5.11.13): run_tests.sh's loop_python check
# through cstar.exe — tests/loop/server.cst echoes on the loop for 50
# concurrent Python clients (tests/loop/clients.py), 64 KiB each in random
# pieces. The server gives up after 20 seconds and is killed in every branch.
d=""
if [ -z "$py" ]; then
  e2e_skipped loop_winsock "no Python on this machine"
else
  rm -f "$w/loop.port"
  win_cstar "$run_root/cache" "$run_root/tmp" run tests/loop/server.cst "$(winpath "$w/loop.port")" \
    >"$w/loop.s.out" 2>"$w/loop.s.err" &
  tcp_pid=$!
  loop_port=""
  for _ in $(seq 1 600); do  # the first run of server.cst compiles it
    loop_port="$(head -n 1 "$w/loop.port" 2>/dev/null | tr -d '\r')"
    [ -n "$loop_port" ] && break
    kill -0 "$tcp_pid" 2>/dev/null || break
    sleep 0.05
  done
  if [ -n "$loop_port" ]; then
    py_out="$("$py" tests/loop/clients.py "$loop_port" 2>&1 | tr -d '\r')"
    [ "$py_out" = "50 ok" ] ||
      d+="  python clients printed: $(printf '%s\n' "$py_out" | head -n 5)"$'\n'
    wait "$tcp_pid"
    rc=$?
    [ "$rc" -eq 0 ] || d+="  cstar server: exit $rc"$'\n'
    [ "$(tr -d '\r' <"$w/loop.s.out")" = "cstar loop server 50 3276800" ] ||
      d+="  cstar server printed: $(head -n 3 "$w/loop.s.out")"$'\n'
    [ -s "$w/loop.s.err" ] && d+="  cstar server stderr: $(head -n 3 "$w/loop.s.err")"$'\n'
  else
    d+="  the cstar server did not start: $(head -n 3 "$w/loop.s.err")"$'\n'
  fi
  kill "$tcp_pid" 2>/dev/null
  wait "$tcp_pid" 2>/dev/null
  tcp_pid=""
  e2e loop_winsock "$d"
fi

# The HTTP server (SPEC §5.11.14): run_tests.sh's http_python check through
# cstar.exe — tests/httpserver/server.cst serves 1 000 keep-alive requests,
# the edge script and the static files of a folder the client fills
# (tests/httpserver/client.py, told "windows" so it skips the POSIX-only
# links and permissions). The same server output and stderr line as Linux;
# the server gives up after 20 seconds and is killed in every branch.
d=""
if [ -z "$py" ]; then
  e2e_skipped http_winsock "no Python on this machine"
else
  rm -rf "$w/hs.port" "$w/hs.www"
  mkdir "$w/hs.www"
  win_cstar "$run_root/cache" "$run_root/tmp" run tests/httpserver/server.cst \
    "$(winpath "$w/hs.port")" "$(winpath "$w/hs.www")" >"$w/hs.s.out" 2>"$w/hs.s.err" &
  tcp_pid=$!
  hs_port=""
  for _ in $(seq 1 600); do  # the first run of server.cst compiles it
    hs_port="$(head -n 1 "$w/hs.port" 2>/dev/null | tr -d '\r')"
    [ -n "$hs_port" ] && break
    kill -0 "$tcp_pid" 2>/dev/null || break
    sleep 0.05
  done
  if [ -n "$hs_port" ]; then
    py_out="$("$py" tests/httpserver/client.py "$hs_port" "$w/hs.www" windows 2>&1 | tr -d '\r')"
    [ "$py_out" = "http ok" ] ||
      d+="  python client printed: $(printf '%s\n' "$py_out" | head -n 8)"$'\n'
    wait "$tcp_pid"
    rc=$?
    [ "$rc" -eq 0 ] || d+="  cstar server: exit $rc"$'\n'
    [ "$(tr -d '\r' <"$w/hs.s.out")" = "cstar http server 1008" ] ||
      d+="  cstar server printed: $(head -n 3 "$w/hs.s.out")"$'\n'
    [ "$(tr -d '\r' <"$w/hs.s.err")" = "tests/httpserver/server.cst:26: runtime error: boom from the client" ] ||
      d+="  cstar server stderr: $(head -n 3 "$w/hs.s.err")"$'\n'
  else
    d+="  the cstar server did not start: $(head -n 3 "$w/hs.s.err")"$'\n'
  fi
  kill "$tcp_pid" 2>/dev/null
  wait "$tcp_pid" 2>/dev/null
  tcp_pid=""
  e2e http_winsock "$d"
fi

# Packages (SPEC §16): tests/pkg/run.sh, as on Linux, without
# pkg_owner (Windows does not compare owners).
pkg_checks="pkg_path pkg_errors pkg_isolation pkg_lock pkg_changed pkg_lock_errors pkg_install pkg_versions pkg_hostile pkg_install_errors pkg_add pkg_add_errors pkg_new pkg_new_errors"
rm -rf "$w/pkg"
mkdir "$w/pkg"
# shellcheck disable=SC2086
/usr/bin/timeout -k 10 300 bash tests/pkg/run.sh "$w/pkg" $pkg_checks \
  >"$w/pkg.txt" 2>&1 </dev/null
pkg_rc=$?
for c in $pkg_checks; do
  if [ -f "$w/pkg/$c.skip" ]; then
    e2e_skipped "$c" "$(cat "$w/pkg/$c.skip")"
    continue
  fi
  d="$(cat "$w/pkg/$c.detail" 2>/dev/null || {
    # 124: timeout ended tests/pkg/run.sh; 137: it had to kill it.
    if [ "$pkg_rc" -eq 124 ] || [ "$pkg_rc" -eq 137 ]; then
      echo "  no result: the package checks were ended after 300 s, and this one had not finished"
    else
      echo "  no result:"
    fi
    tail -n 5 "$w/pkg.txt" | cut -c1-300 | sed 's/^/    /'
  })"
  e2e "$c" "${d:+$d$'\n'}"
done

# Background programs (SPEC §10.1): tests/pm/run_windows.sh. `cstar enable` is
# not among them, because it changes the user's registry; the setup's install
# test (tests/dist/test_windows_setup.ps1) has it.
pm_checks="pm_win_detach pm_win_crash pm_win_stop pm_win_restart pm_win_follow"
if [ -z "$py" ]; then
  for c in $pm_checks; do e2e_skipped "$c" "no Python on this machine"; done
else
  rm -rf "$w/pm"
  mkdir "$w/pm"
  pm_start=$SECONDS
  # After the limit it has a minute to delete its apps.
  CSTAR_POWERSHELL="$powershell" CSTAR_PY="$py" /usr/bin/timeout -k 60 300 \
    bash tests/pm/run_windows.sh "$w/pm" $pm_checks >"$w/pm.txt" 2>&1 </dev/null
  for c in $pm_checks; do
    d="$(cat "$w/pm/$c.detail" 2>/dev/null || {
      echo "  no result after $((SECONDS - pm_start)) s; its last commands:"
      tail -n 4 "$w/pm.txt" "$w/pm/$c.trace" 2>&1 | cut -c1-300 | sed 's/^/    /'
    })"
    e2e "$c" "${d:+$d$'\n'}"
  done
fi

# tcp_connect on loopback, timed (SPEC §5.11.12): ::1 is refused by a
# listener on 127.0.0.1 only, and `localhost` tries ::1 first, then connects
# to 127.0.0.1. Linux refuses at once; Windows first retries the SYN, for
# about 2 s. The program times both calls itself (clock(): no compile time in
# it), and the times go into the end-to-end summary line, which CI turns into
# a public notice.
cat >"$w/tcpl.cst" <<'EOF'
l = tcp_listen("127.0.0.1", 0)
t0 = clock()
try:
    tcp_connect("::1", l.port, 10)
    r = "connected"
except OSError as e:
    r = "refused" if "connection refused" in str(e) else str(e)
t1 = clock()
c = tcp_connect("localhost", l.port, 10)
t2 = clock()
s = l.accept()
print(r, int((t1 - t0) * 1000.0), c.peer_host, int((t2 - t1) * 1000.0))
EOF
d=""
win_cstar "$run_root/cache" "$run_root/tmp" run "$rw/tcpl.cst" >"$w/tcpl.out" 2>"$w/tcpl.err"
rc=$?
[ "$rc" -eq 0 ] || d+="  exit $rc"$'\n'
[ -s "$w/tcpl.err" ] && d+="  stderr: $(head -n 3 "$w/tcpl.err")"$'\n'
read -r tl_r tl_ms6 tl_host tl_ms tl_rest <<<"$(tr -d '\r' <"$w/tcpl.out")"
if [ "$tl_r" = refused ] && [ "$tl_host" = 127.0.0.1 ] && [ -z "$tl_rest" ] &&
  [[ "$tl_ms6" =~ ^[0-9]+$ ]] && [[ "$tl_ms" =~ ^[0-9]+$ ]]; then
  e2e_info="tcp: ::1 refused in $tl_ms6 ms, localhost -> 127.0.0.1 in $tl_ms ms"
else
  d+="  printed: $(head -n 3 "$w/tcpl.out")"$'\n'
fi
e2e tcp_localhost_win "$d"

# args()/env() (SPEC §5.11.10, §10): the argenv check of run_tests.sh through
# cstar.exe run and a built .exe — the arguments come from the wide command
# line and the values from the wide environment, as UTF-8, so the output is
# the same tests/argenv/expected.out as Linux. The probe is started by
# tests/argenv/run_windows.ps1, which sets the variables inside Windows and
# passes a raw command line: WSLENV drops a variable whose value is empty, so
# CSTAR_T2="" would never reach Windows from WSL, and the same helper keeps
# the check identical in Git Bash.
argenv_ps() {  # argenv_ps ARGS... — the helper, run by Windows PowerShell
  "$powershell" -NoProfile -NonInteractive -ExecutionPolicy Bypass \
    -File "$(winpath tests/argenv/run_windows.ps1)" \
    -WorkDir "$(winpath "$repo_root")" \
    -Cache "$(winpath "$run_root/cache")" -Temp "$(winpath "$run_root/tmp")" "$@"
}
d=""
argenv_ps -Exe "$(winpath "$CSTAR_WIN_EXE")" -Mode run -Probe 'tests\argenv\probe.cst' \
  -Out "$(winpath "$w")\\argenv.run" -Err "$(winpath "$w")\\argenv.err" >/dev/null 2>&1
rc=$?
[ "$rc" -eq 0 ] || d+="  run: exit $rc: $(head -n 3 "$w/argenv.err" 2>/dev/null)"$'\n'
cmp -s tests/argenv/expected.out "$w/argenv.run" ||
  d+="$(diff -u tests/argenv/expected.out "$w/argenv.run" | head -n 20 | sed 's/^/    /')"$'\n'
win_cstar "$run_root/cache" "$run_root/tmp" build tests/argenv/probe.cst \
  -o "$rw/argenv.exe" >/dev/null 2>"$w/argenv.berr" ||
  d+="  build failed: $(head -n 3 "$w/argenv.berr")"$'\n'
if [ -f "$w/argenv.exe" ]; then
  argenv_ps -Exe "$(winpath "$w/argenv.exe")" -Mode exe \
    -Out "$(winpath "$w")\\argenv.built" -Err "$(winpath "$w")\\argenv.berr2" >/dev/null 2>&1
  cmp -s tests/argenv/expected.out "$w/argenv.built" ||
    d+="  argenv.exe:"$'\n'"$(diff -u tests/argenv/expected.out "$w/argenv.built" | head -n 20 | sed 's/^/    /')"$'\n'
fi
e2e argenv_utf8 "$d"

# extern on Windows (SPEC §15.4 "Search"): a bare name is looked for in the
# program's folder and System32 only. tests/winext/search.cst, built into
# app/ with the test library next to it as winsearch.dll, loads it from any
# current folder. A copy of the .exe in bare/ (no DLL) must fail with the
# exact names tried, although winsearch.dll is in the current folder and in a
# folder first on PATH. With `run`, the program's folder is the cache, so a
# DLL next to the source is not found either.
d=""
x="$w/dllsearch"
rx="$rw/dllsearch"
mkdir -p "$x/app" "$x/bare" "$x/cwd" "$x/onpath" "$x/src"
for f in app cwd onpath src; do cp "$ffi_dir/cstest.dll" "$x/$f/winsearch.dll"; done
cp tests/winext/search.cst "$x/src/search.cst"
win_cstar "$run_root/cache" "$run_root/tmp" build tests/winext/search.cst \
  -o "$rx/app/search.exe" >/dev/null 2>"$x/b.err" ||
  d+="  build failed: $(head -n 3 "$x/b.err")"$'\n'
if [ -f "$x/app/search.exe" ]; then
  cp "$x/app/search.exe" "$x/bare/search.exe"
  (cd "$w" && "$x/app/search.exe" >"$x/app.out" 2>"$x/app.err")
  rc=$?
  [ "$rc" -eq 0 ] || d+="  app/search.exe: exit $rc: $(head -n 3 "$x/app.err")"$'\n'
  cmp -s tests/winext/search_found.out "$x/app.out" ||
    d+="  app/search.exe (DLL in its folder): got '$(cat "$x/app.out")'"$'\n'
  (cd "$x/cwd" && PATH="$x/onpath:$CSTAR_WIN_PATH" "$x/bare/search.exe" \
    >"$x/bare.out" 2>"$x/bare.err")
  rc=$?
  [ "$rc" -eq 0 ] || d+="  bare/search.exe: exit $rc: $(head -n 3 "$x/bare.err")"$'\n'
  cmp -s tests/winext/search_missing.out "$x/bare.out" ||
    d+="  bare/search.exe (DLL only in the current folder and on PATH): got '$(cat "$x/bare.out")'"$'\n'
fi
(cd "$x/src" && win_cstar "$run_root/cache" "$run_root/tmp" run search.cst \
  >"$x/run.out" 2>"$x/run.err")
rc=$?
[ "$rc" -eq 0 ] || d+="  run: exit $rc: $(head -n 3 "$x/run.err")"$'\n'
cmp -s tests/winext/search_missing.out "$x/run.out" ||
  d+="  run (DLL next to the source): got '$(cat "$x/run.out")'"$'\n'
e2e extern_dll_search "$d"

# A failed load is retried at the next call (SPEC §15.4 "When"), as
# run_tests.sh's extern_retry: tests/winext/retry.cst copies the test library
# to ./r.dll itself between its two calls. The first error names the resolved
# path: the source's canonical folder, joined with `\` only.
d=""
x="$w/retry"
mkdir -p "$x"
rm -f "$x/r.dll"
cp tests/winext/retry.cst "$x/retry.cst"
win_cstar "$run_root/cache" "$run_root/tmp" run "$rw/retry/retry.cst" \
  "$(winpath "$ffi_dir/cstest.dll")" "$(winpath "$x/r.dll")" \
  >"$x/out" 2>"$x/err"
rc=$?
[ "$rc" -eq 0 ] || d+="  exit $rc: $(head -n 3 "$x/err")"$'\n'
want="$(sed "s|@DIR@|$(winpath "$x" | sed 's/[\\&|]/\\&/g')|" tests/winext/retry.out)"
[ "$(cat "$x/out")" = "$want" ] ||
  d+="  expected:"$'\n'"$want"$'\n'"  got:"$'\n'"$(cat "$x/out")"$'\n'
e2e extern_retry_win "$d"

# A relative library path keys the run cache on Windows too (SPEC §14.7,
# §15.4), as run_tests.sh's extern_cache: tests/winext/tag.cst in two folders,
# each with its own lib/cstest.dll (cst_tag() 1 and 2), run from its folder
# with one shared cache, must print that folder's tag every time.
d=""
x="$w/extcache"
mkdir -p "$x/cache"
for t in 1 2; do
  mkdir -p "$x/f$t"
  cp tests/winext/tag.cst "$x/f$t/tag.cst"
  CST_TAG=$t CC="$sdk/toolchain/bin/clang.exe" bash tests/ffi/build.sh --dll "$x/f$t/lib" \
    2>"$x/lib.err" || d+="  cannot build the tag $t library: $(head -n 3 "$x/lib.err")"$'\n'
done
for t in 1 2 1 2; do
  got="$(cd "$x/f$t" && win_cstar "$x/cache" "$run_root/tmp" run tag.cst 2>&1)"
  [ "$got" = "$t" ] || d+="  run in f$t: expected '$t', got '$got'"$'\n'
done
n_exe="$(find "$x/cache" -name '*.exe' | wc -l | tr -d ' ')"
[ "$n_exe" = 2 ] || d+="  expected 2 cached programs, found $n_exe"$'\n'
e2e extern_cache_win "$d"

# Another process's memory (SPEC §15.6), as run_tests.sh's procmem checks:
# tests/procmem/target.c built with the SDK's clang, tests/procmem/peek.cst
# with cstar.exe. Windows needs no `allow`: a same-user process opens. The
# System process (pid 4) refuses every program that has not enabled
# SeDebugPrivilege. A process that has exited gives `no process with id`
# when no handle to it is left, else the open succeeds and the read gives
# `cannot read` (SPEC §15.6: the handle stays valid); both are accepted.
x="$w/procmem"
rx="$rw/procmem"
mkdir -p "$x"
pm_setup=""
"$sdk/toolchain/bin/clang.exe" -std=c11 -O2 -Wall -Wextra -Werror \
  "$(winpath "$repo_root/tests/procmem/target.c")" -o "$(winpath "$x/target.exe")" \
  2>"$x/cc.err" || pm_setup+="  cannot build target.exe: $(head -n 3 "$x/cc.err")"$'\n'
win_cstar "$run_root/cache" "$run_root/tmp" build tests/procmem/peek.cst -o "$rx/peek.exe" \
  >/dev/null 2>"$x/b.err" || pm_setup+="  cannot build peek.exe: $(head -n 3 "$x/b.err")"$'\n'
d="$pm_setup"
if [ -z "$d" ]; then
  rm -f "$x/go" "$x/t.out"
  # stdin is a pipe whose writer sends one line once $x/go exists (at most 60 s)
  { for _ in $(seq 1 1200); do [ -f "$x/go" ] && break; sleep 0.05; done; echo go; } |
    "$x/target.exe" >"$x/t.out" 2>&1 &
  pm_proc=$!
  pm_tpid=""
  pm_taddr=""
  for _ in $(seq 1 200); do
    read -r pm_tpid pm_taddr <"$x/t.out" 2>/dev/null
    pm_taddr="${pm_taddr%$'\r'}"
    [ -n "$pm_taddr" ] && break
    sleep 0.05
  done
  if [ -z "$pm_taddr" ]; then
    d+="  the target did not start: $(head -n 3 "$x/t.out")"$'\n'
  else
    got="$("$x/peek.exe" rw "$pm_tpid" "$pm_taddr" 2>&1)"
    want="[136, 119, 102, 85, 68, 51, 34, 17]"$'\n'"[42, 0, 0, 0, 0, 0, 0, 0]"$'\n'"ok"
    [ "$got" = "$want" ] || d+="  peek rw: expected:"$'\n'"$want"$'\n'"  got:"$'\n'"$got"$'\n'
  fi
  touch "$x/go"
  wait "$pm_proc" 2>/dev/null
  got="$(sed -n 2p "$x/t.out" | tr -d '\r')"
  [ "$got" = 42 ] || d+="  the target holds '$got' afterwards, expected 42"$'\n'
fi
e2e procmem_other_win "$d"
d="$pm_setup"
if [ -z "$d" ]; then
  got="$("$x/peek.exe" open 4 2>&1)"
  [ "$got" = "permission denied for process PID" ] ||
    d+="  peek open 4: expected 'permission denied for process PID', got '$got'"$'\n'
fi
e2e procmem_denied_win "$d"
d="$pm_setup"
if [ -z "$d" ]; then
  "$x/target.exe" </dev/null >"$x/gone.out" 2>&1
  read -r pm_tpid pm_taddr <"$x/gone.out"
  pm_taddr="${pm_taddr%$'\r'}"
  if [ -z "${pm_taddr:-}" ]; then
    d+="  the target did not run: $(head -n 3 "$x/gone.out")"$'\n'
  else
    got="$("$x/peek.exe" gone "$pm_tpid" "$pm_taddr" 2>&1)"
    case "$got" in
      "no process with id PID" | "cannot read 8 bytes at 0xADDR in process PID") ;;
      *) d+="  peek gone: got '$got'"$'\n' ;;
    esac
  fi
fi
e2e procmem_gone_win "$d"

echo "end-to-end: $e2e_pass passed, $e2e_fail failed, $e2e_skip skipped${e2e_info:+; $e2e_info}"

# ---- throw/catch timing (information) --------------------------------------
# Timed inside the program (clock()), so process start and the virus scan of
# a freshly written .exe (its first run) are not counted. cstar_rt.h makes
# setjmp skip MinGW's SEH unwinding; the rest of the gap is the allocator.
cat >"$w/exc.cst" <<'EOF'
t0 = clock()
n = 0
i = 0
while i < 1000000:
    try:
        raise ValueError("x")
    except ValueError:
        n = n + 1
    i = i + 1
print(int((clock() - t0) * 1000.0))
EOF
win_cstar "$run_root/cache" "$run_root/tmp" build "$rw/exc.cst" -o "$rw/exc.exe" >/dev/null 2>&1
if [ "$mode" = wsl ] && [ -x build/cstar ]; then
  build/cstar build "$w/exc.cst" -o "$w/exc-linux" >/dev/null 2>&1
fi
if [ -f "$w/exc.exe" ]; then
  "$w/exc.exe" >/dev/null # first run: the virus scan
  if [ -f "$w/exc-linux" ]; then
    echo "throw/catch x1000000: Linux $("$w/exc-linux") ms, Windows $("$w/exc.exe") ms"
  else
    echo "throw/catch x1000000: Windows $("$w/exc.exe") ms"
  fi
fi

if [ "$e2e_skip" -gt 0 ] && [ "${CI:-}" = true ]; then
  echo "error: $e2e_skip end-to-end check(s) skipped; CI must run every check"
  exit 1
fi
[ "$fail" -eq 0 ] && [ "$e2e_fail" -eq 0 ]
