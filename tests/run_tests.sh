#!/usr/bin/env bash
# tests/run_tests.sh — cstar test harness.
#
# For each tests/cases/*.cst:
#   * runs `build/cstar run <case>` capturing stdout/stderr/exit code;
#     stdin is the optional <case>.in file, or /dev/null (end of input)
#     when absent, so input() can never hang the harness;
#   * <name>.out  (required) — exact byte match of stdout;
#   * <name>.err  (optional) — every line must appear as a substring of
#     stderr; when absent, stderr must be empty;
#   * <name>.exit (optional) — expected exit code, default 0.
# The extern cases (ext_*, rt_ext_*) call the test library tests/ffi/cstest.c,
# which tests/ffi/build.sh builds into tests/cases/lib/ffi/ first.
# Plus fifty-two CLI-level extra checks: `check` on a valid case, `check` on a
# compile-error case, `build` + direct execution of a valid case, `.cst`
# acceptance (run, bare form, default build name), the rejection of the
# removed `.pen`/`.pent` extensions, caching with no `sha256sum` on PATH
# (no_sha256sum), strict and valid `check` on imports, no `pentest` alias,
# the `index.cst` default entry, CSTAR_PATH (and the removed PENTEST_PATH and
# `.pen` modules), the in-place text append in the generated C
# (text_build_grow), a run that cannot cache leaving nothing in $TMPDIR
# (cacheless_cleanup), the built-in SHA-256 against its test vectors and
# `sha256sum` (sha256_builtin), the HTTP builtins against a local echo server
# (http_local; needs python3), the TCP builtins against Python's socket module
# (tcp_python; needs python3), the event loop against 50 Python clients
# (loop_python; needs python3), the HTTP server against Python's http.client
# (http_python; needs python3), args()/env()
# with real arguments and variables through run and build (argenv),
# local C headers in the run-cache key (header_cache), the entry path as
# given in the run-cache key (source_path_cache), a relative extern library
# path in the key and in a built program (extern_cache), a library that
# appears between two extern calls (extern_retry), another process's
# memory (procmem_other, procmem_denied, procmem_gone; tests/procmem/),
# no warning about the CPU from clang 18 on an AVX10 machine
# (clang_avx10_quiet), the twelve checks of the background-program commands
# (pm_*; tests/pm/run.sh, needs ps, setsid and python3), and the thirteen of packages
# (pkg_*; tests/pkg/run.sh; pkg_owner needs root or sudo).
# A check that cannot run on this machine is reported as SKIP; under CI
# (CI=true) a skip fails the run.

set -u

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd "$script_dir/.." && pwd)"
cd "$repo_root" || exit 1

cstar="build/cstar"
if [ ! -x "$cstar" ]; then
  echo "$cstar not found; running make..."
  if ! make -s; then
    echo "error: failed to build $cstar" >&2
    exit 1
  fi
fi

# Isolation: private cache dir and private scratch dir per harness run.
export XDG_CACHE_HOME
XDG_CACHE_HOME="$(mktemp -d)"
work="$(mktemp -d)"
http_pid=""
tcp_pid=""
loop_pid=""
hs_pid=""
pm_proc=""
bg_proc=""
pkg_proc=""
trap '[ -n "$pkg_proc" ] && kill "$pkg_proc" 2>/dev/null; [ -n "$http_pid" ] && kill "$http_pid" 2>/dev/null; [ -n "$tcp_pid" ] && kill "$tcp_pid" 2>/dev/null; [ -n "$loop_pid" ] && kill "$loop_pid" 2>/dev/null; [ -n "$hs_pid" ] && kill "$hs_pid" 2>/dev/null; [ -n "$pm_proc" ] && kill "$pm_proc" 2>/dev/null; [ -n "$bg_proc" ] && kill "$bg_proc" 2>/dev/null && wait "$bg_proc" 2>/dev/null; rm -rf "$XDG_CACHE_HOME" "$work"' EXIT

pass=0
fail=0
skip=0
failure_names=()

report_pass() {
  pass=$((pass + 1))
  echo "PASS $1 $2"
}

report_fail() {
  fail=$((fail + 1))
  failure_names+=("$2")
  echo "FAIL $1 $2"
  if [ -n "${3:-}" ]; then
    printf '%s\n' "$3" | head -n 40
  fi
}

report_skip() {
  skip=$((skip + 1))
  echo "SKIP $1 $2 ($3)"
}

# The native library of the extern cases (SPEC §15.4), rebuilt every run.
if ! bash tests/ffi/build.sh; then
  echo "error: cannot build the extern test library (tests/ffi/build.sh)" >&2
  exit 1
fi

shopt -s nullglob
cases=(tests/cases/*.cst)
if [ "${#cases[@]}" -eq 0 ]; then
  echo "error: no test cases found in tests/cases" >&2
  exit 1
fi

# Background programs (SPEC §10.1): real processes, tests/pm/run.sh. It mostly
# waits (restart delays, the 5 s before SIGKILL), so it runs beside the cases;
# its results are reported at the end.
# Packages (SPEC §16): tests/pkg/run.sh, beside the cases too. Its results are
# read at the end.
pkg_checks="pkg_path pkg_errors pkg_isolation pkg_owner pkg_lock pkg_changed pkg_lock_errors pkg_install pkg_versions pkg_hostile pkg_install_errors pkg_add pkg_add_errors pkg_new pkg_new_errors"
mkdir "$work/pkg"
# shellcheck disable=SC2086
CSTAR_BIN="$repo_root/$cstar" bash tests/pkg/run.sh "$work/pkg" $pkg_checks \
  >"$work/pkg.txt" 2>&1 </dev/null &
pkg_proc=$!

bg_missing=""
for tool in ps setsid python3; do
  command -v "$tool" >/dev/null 2>&1 || bg_missing+=" $tool"
done
if [ -z "$bg_missing" ]; then
  mkdir -p "$work/pm"
  bash tests/pm/run.sh "$cstar" "$work/pm" >"$work/pm.txt" 2>&1 </dev/null &
  bg_proc=$!
fi

n=0
for src in "${cases[@]}"; do
  n=$((n + 1))
  base="${src%.cst}"
  name="$(basename "$base")"

  stdout_file="$work/$name.stdout"
  stderr_file="$work/$name.stderr"

  stdin_file="/dev/null"
  if [ -f "$base.in" ]; then stdin_file="$base.in"; fi

  "$cstar" run "$src" <"$stdin_file" >"$stdout_file" 2>"$stderr_file"
  actual_exit=$?

  detail=""

  expected_exit=0
  if [ -f "$base.exit" ]; then
    expected_exit="$(tr -d '[:space:]' <"$base.exit")"
  fi
  if [ "$actual_exit" -ne "$expected_exit" ]; then
    detail+="  exit code: expected $expected_exit, got $actual_exit"$'\n'
  fi

  if [ ! -f "$base.out" ]; then
    detail+="  missing required sidecar: $base.out"$'\n'
  elif ! cmp -s "$base.out" "$stdout_file"; then
    detail+="  stdout mismatch (expected vs actual):"$'\n'
    detail+="$(diff -u "$base.out" "$stdout_file" | head -n 20 | sed 's/^/    /')"$'\n'
  fi

  if [ -f "$base.err" ]; then
    while IFS= read -r line || [ -n "$line" ]; do
      [ -z "$line" ] && continue
      if ! grep -F -q -- "$line" "$stderr_file"; then
        detail+="  stderr missing expected substring: $line"$'\n'
        detail+="  actual stderr:"$'\n'
        detail+="$(head -n 10 "$stderr_file" | sed 's/^/    /')"$'\n'
      fi
    done <"$base.err"
  elif [ -s "$stderr_file" ]; then
    detail+="  unexpected stderr output:"$'\n'
    detail+="$(head -n 10 "$stderr_file" | sed 's/^/    /')"$'\n'
  fi

  if [ -n "$detail" ]; then
    report_fail "$n" "$name" "$detail"
  else
    report_pass "$n" "$name"
  fi
done

# Extra check (a): `check` on a valid case — exit 0, completely silent.
n=$((n + 1))
valid_case="tests/cases/arithmetic.cst"
detail=""
"$cstar" check "$valid_case" >"$work/cv.out" 2>"$work/cv.err"
cv_exit=$?
if [ "$cv_exit" -ne 0 ]; then
  detail+="  check exited $cv_exit, expected 0"$'\n'
fi
if [ -s "$work/cv.out" ]; then
  detail+="  check wrote to stdout:"$'\n'
  detail+="$(head -n 10 "$work/cv.out" | sed 's/^/    /')"$'\n'
fi
if [ -s "$work/cv.err" ]; then
  detail+="  check wrote to stderr:"$'\n'
  detail+="$(head -n 10 "$work/cv.err" | sed 's/^/    /')"$'\n'
fi
if [ -n "$detail" ]; then
  report_fail "$n" "check_valid" "$detail"
else
  report_pass "$n" "check_valid"
fi

# Extra check (b): `check` on a compile-error case — nonzero exit.
n=$((n + 1))
error_case="tests/cases/err_undefined_function.cst"
detail=""
if "$cstar" check "$error_case" >"$work/ce.out" 2>"$work/ce.err"; then
  detail="  check exited 0, expected nonzero"$'\n'
fi
if [ -n "$detail" ]; then
  report_fail "$n" "check_error" "$detail"
else
  report_pass "$n" "check_error"
fi

# Extra check (c): `build` a valid case, run the produced binary directly.
n=$((n + 1))
detail=""
if "$cstar" build "$valid_case" -o "$work/x" \
    >"$work/br.out" 2>"$work/br.err"; then
  expected_build_exit=0
  if [ -f "${valid_case%.cst}.exit" ]; then
    expected_build_exit="$(tr -d '[:space:]' <"${valid_case%.cst}.exit")"
  fi
  "$work/x" >"$work/br.run.out" 2>"$work/br.run.err"
  br_exit=$?
  if [ "$br_exit" -ne "$expected_build_exit" ]; then
    detail+="  built binary exit: expected $expected_build_exit, got $br_exit"$'\n'
  fi
  if ! cmp -s "${valid_case%.cst}.out" "$work/br.run.out"; then
    detail+="  built binary stdout mismatch (expected vs actual):"$'\n'
    detail+="$(diff -u "${valid_case%.cst}.out" "$work/br.run.out" | head -n 20 | sed 's/^/    /')"$'\n'
  fi
else
  detail+="  build failed:"$'\n'
  detail+="$(head -n 10 "$work/br.err" | sed 's/^/    /')"$'\n'
fi
if [ -n "$detail" ]; then
  report_fail "$n" "build_roundtrip" "$detail"
else
  report_pass "$n" "build_roundtrip"
fi

expected_out="${valid_case%.cst}.out"

# check_source_ext DIR FILE LABEL — `cstar run FILE` and the bare `cstar FILE`
# form both print the valid case's output, and `cstar build FILE` (run in DIR)
# writes the default output DIR/script (the basename without its extension).
check_source_ext() {
  local dir="$1" file="$2" label="$3" out_name="$4"
  mkdir -p "$dir"
  cp "$valid_case" "$dir/$file"
  "$cstar" run "$dir/$file" >"$dir/r1.out" 2>"$dir/r1.err"
  local e1=$?
  if [ "$e1" -ne 0 ] || ! cmp -s "$expected_out" "$dir/r1.out"; then
    detail+="  [$label] 'cstar run $file' exited $e1 or printed the wrong output"$'\n'
    detail+="$(head -n 10 "$dir/r1.err" | sed 's/^/    /')"$'\n'
  fi
  "$cstar" "$dir/$file" >"$dir/r2.out" 2>"$dir/r2.err"
  local e2=$?
  if [ "$e2" -ne 0 ] || ! cmp -s "$expected_out" "$dir/r2.out"; then
    detail+="  [$label] bare 'cstar $file' exited $e2 or printed the wrong output"$'\n'
  fi
  (
    cd "$dir" || exit 1
    "$repo_root/$cstar" build "$file"
  ) >"$dir/b.out" 2>"$dir/b.err"
  if [ ! -x "$dir/$out_name" ]; then
    detail+="  [$label] 'cstar build $file' did not produce ./$out_name"$'\n'
    detail+="$(head -n 10 "$dir/b.err" | sed 's/^/    /')"$'\n'
  elif ! "$dir/$out_name" | cmp -s "$expected_out" -; then
    detail+="  [$label] built ./$out_name printed the wrong output"$'\n'
  fi
}

# Extra check (d): `.cst` source extension — run, bare form, and `build`
# maps `script.cst` to the default output `./script` (no extension).
n=$((n + 1))
detail=""
check_source_ext "$work/ext_cst" "script.cst" ".cst" "script"
if [ -n "$detail" ]; then
  report_fail "$n" "cst_extension" "$detail"
else
  report_pass "$n" "cst_extension"
fi

# Extra check (d2): the legacy `.pen` / `.pent` extensions were removed in
# cstar 0.4 (SPEC §10): run, the bare form, build and check reject them with
# exit 2, the path rule and a hint to rename the file to `.cst`; `.pentest`
# stays rejected, without the hint.
n=$((n + 1))
detail=""
mkdir -p "$work/ext_legacy"
for le_ext in pen pent; do
  cp "$valid_case" "$work/ext_legacy/script.$le_ext"
  for le_cmd in run bare build check; do
    if [ "$le_cmd" = bare ]; then
      (cd "$work/ext_legacy" && "$repo_root/$cstar" "script.$le_ext") \
        >"$work/ext_legacy/o" 2>"$work/ext_legacy/e"
    else
      (cd "$work/ext_legacy" && "$repo_root/$cstar" "$le_cmd" "script.$le_ext") \
        >"$work/ext_legacy/o" 2>"$work/ext_legacy/e"
    fi
    le_exit=$?
    if [ "$le_exit" -ne 2 ] ||
      ! grep -F -q "source path must end with '.cst': 'script.$le_ext'" "$work/ext_legacy/e" ||
      ! grep -F -q "rename it to 'script.cst' (the .pen/.pent extensions were removed in cstar 0.4)" \
        "$work/ext_legacy/e" ||
      [ -s "$work/ext_legacy/o" ]; then
      detail+="  [$le_cmd script.$le_ext] expected exit 2 + rename hint, got $le_exit:"$'\n'
      detail+="$(head -n 3 "$work/ext_legacy/e" | sed 's/^/    /')"$'\n'
    fi
  done
done
[ -e "$work/ext_legacy/script" ] && detail+="  'build script.pen' produced ./script"$'\n'
cp "$valid_case" "$work/ext_legacy/script.pentest"
(cd "$work/ext_legacy" && "$repo_root/$cstar" run script.pentest) \
  >"$work/ext_legacy/o" 2>"$work/ext_legacy/e"
le_exit=$?
if [ "$le_exit" -ne 2 ] ||
  ! grep -F -q "source path must end with '.cst': 'script.pentest'" "$work/ext_legacy/e" ||
  grep -F -q "rename it to" "$work/ext_legacy/e"; then
  detail+="  [run script.pentest] expected exit 2 without a hint, got $le_exit:"$'\n'
  detail+="$(head -n 3 "$work/ext_legacy/e" | sed 's/^/    /')"$'\n'
fi
if [ -n "$detail" ]; then
  report_fail "$n" "legacy_extensions_rejected" "$detail"
else
  report_pass "$n" "legacy_extensions_rejected"
fi

# Extra check (e): caching needs no external hash tool (SPEC §10: the run
# cache key uses a SHA-256 built into cstar). With only clang and ld on
# PATH (no `sha256sum`) the valid case compiles, runs and is cached; the
# second run has nothing on PATH at all, not even clang, so it can only
# succeed from the cache. Both runs print the expected output and exit 0,
# and no scratch or hash file is left in $TMPDIR. (History: before the
# built-in hash, a missing sha256sum disabled caching, and earlier still
# killed the driver with SIGPIPE, exit 141.)
n=$((n + 1))
detail=""
mkdir -p "$work/onlybin" "$work/emptybin" "$work/notmp" "$work/nocache"
ln -sf "$(command -v clang)" "$work/onlybin/clang"
ln -sf "$(command -v ld)" "$work/onlybin/ld"
for nh_pass in 1 2; do
  nh_path="$work/onlybin"
  [ "$nh_pass" = 2 ] && nh_path="$work/emptybin"
  PATH="$nh_path" TMPDIR="$work/notmp" XDG_CACHE_HOME="$work/nocache" \
    "$cstar" run "$valid_case" >"$work/nh$nh_pass.out" 2>"$work/nh$nh_pass.err"
  nh_exit=$?
  if [ "$nh_exit" -ne 0 ]; then
    detail+="  run $nh_pass without sha256sum exited $nh_exit"$'\n'
    detail+="$(head -n 10 "$work/nh$nh_pass.err" | sed 's/^/    /')"$'\n'
  fi
  if ! cmp -s "${valid_case%.cst}.out" "$work/nh$nh_pass.out"; then
    detail+="  run $nh_pass without sha256sum: stdout mismatch"$'\n'
    detail+="$(diff -u "${valid_case%.cst}.out" "$work/nh$nh_pass.out" | head -n 20 | sed 's/^/    /')"$'\n'
  fi
done
nh_left="$(cd "$work/notmp" && find . -mindepth 1 | head -n 5 | tr '\n' ' ')"
[ -z "$nh_left" ] || detail+="  left behind in TMPDIR: $nh_left"$'\n'
if [ -n "$detail" ]; then
  report_fail "$n" "no_sha256sum" "$detail"
else
  report_pass "$n" "no_sha256sum"
fi

# Extra check (f): `check` on a valid multi-file program — silent success.
n=$((n + 1))
detail=""
"$cstar" check tests/cases/imp_check.cst >"$work/ci.out" 2>"$work/ci.err"
ci_exit=$?
if [ "$ci_exit" -ne 0 ]; then
  detail+="  check exited $ci_exit, expected 0"$'\n'
fi
if [ -s "$work/ci.out" ] || [ -s "$work/ci.err" ]; then
  detail+="  check was not silent:"$'\n'
  detail+="$(head -n 10 "$work/ci.out" "$work/ci.err" | sed 's/^/    /')"$'\n'
fi
if [ -n "$detail" ]; then
  report_fail "$n" "check_imports_valid" "$detail"
else
  report_pass "$n" "check_imports_valid"
fi

# Extra check (g): `check` validates unused imported bodies. Run/build prune
# them (imp_unused passes), but strict mode must report the error.
n=$((n + 1))
detail=""
if "$cstar" check tests/cases/imp_unused.cst >"$work/cu.out" 2>"$work/cu.err"; then
  detail="  check exited 0, expected failure for the unused broken body"$'\n'
fi
if ! grep -F -q "lib/broken.cst" "$work/cu.err"; then
  detail+="  diagnostic did not name the imported file:"$'\n'
  detail+="$(head -n 10 "$work/cu.err" | sed 's/^/    /')"$'\n'
fi
if ! grep -F -q "missing_name" "$work/cu.err"; then
  detail+="  diagnostic did not name the unused body's error:"$'\n'
  detail+="$(head -n 10 "$work/cu.err" | sed 's/^/    /')"$'\n'
fi
if [ -n "$detail" ]; then
  report_fail "$n" "check_imports_strict" "$detail"
else
  report_pass "$n" "check_imports_strict"
fi

# Extra check: a runtime error in an imported file is one exact line with the
# path that a compile error in that file has (SPEC §9.3, §14.6), also from a
# built program and with the program given by another path. Then the HTTP
# server's fourth message: a static folder that an imported file registers,
# with a file over the 1 GiB limit (a sparse one).
n=$((n + 1))
detail=""
mkdir -p "$work/irt/lib" "$work/irt/www"
printf 'x = 1\nfail(xs):\n    return xs[9]\nserve(app):\n    app.static("/s", "%s")\n' "$work/irt/www" >"$work/irt/lib/m.cst"
printf 'import lib.m as m\nm.fail([])\n' >"$work/irt/main.cst"
printf 'bad(:\n' >"$work/irt/lib/broken.cst"
printf 'import lib.broken\n' >"$work/irt/broken.cst"
irt_lib="$("$cstar" check "$work/irt/broken.cst" 2>&1 | sed -n '1s/broken\.cst:.*//p')"
case "$irt_lib" in
  /*/irt/lib/) ;;
  *) detail+="  no full path in the compile error: '$irt_lib'"$'\n' ;;
esac
irt_want="${irt_lib}m.cst:3: runtime error: list index out of range"
irt_says() { # irt_says WANT COMMAND...
  local want=$1 got rc
  shift
  got="$("$@" 2>&1 </dev/null)"
  rc=$?
  [ "$rc" -eq 1 ] && [ "$got" = "$want" ] ||
    detail+="  $*: exit $rc, '$got'; expected exit 1, '$want'"$'\n'
}
irt_says "$irt_want" "$cstar" run "$work/irt/main.cst"
irt_says "$irt_want" "$cstar" run "$work/irt/../irt/main.cst"
if "$cstar" build "$work/irt/main.cst" -o "$work/irt/main" >"$work/irt/log" 2>&1; then
  irt_says "$irt_want" "$work/irt/main"
else
  detail+="  build failed: $(cat "$work/irt/log")"$'\n'
fi
truncate -s 1073741825 "$work/irt/www/big.bin"
cat >"$work/irt/static.cst" <<'EOF'
import lib.m as m
app = http_app()
m.serve(app)
app.listen("127.0.0.1", 0)
c = tcp_connect("127.0.0.1", app.port, 5)
got(data):
    if data == b"":
        c.close()
        stop_loop()
c.on_data(got)
c.write("GET /s/big.bin HTTP/1.1\r\nHost: t\r\nConnection: close\r\n\r\n")
run_loop()
app.close()
raise ValueError("end")
EOF
irt_says "${irt_lib}m.cst:5: runtime error: static file '/s/big.bin' is too large
$work/irt/static.cst:14: runtime error: end" "$cstar" run "$work/irt/static.cst"
rm -f "$work/irt/www/big.bin"
if [ -n "$detail" ]; then
  report_fail "$n" "runtime_error_file" "$detail"
else
  report_pass "$n" "runtime_error_file"
fi

# Extra check (h): there is no `pentest` command any more (removed in cstar
# 0.4): make has no rule for build/pentest and `make all` would not create it
# (asked with -n, so a stale copy from an older build doesn't matter), and
# `cstar --version` names cstar.
n=$((n + 1))
detail=""
make -n build/pentest >/dev/null 2>&1 && detail+="  make still has a rule for build/pentest"$'\n'
make -n -B all 2>/dev/null | grep -q pentest && detail+="  'make all' still creates a pentest file"$'\n'
case "$("$cstar" --version 2>&1)" in
  "cstar "*) ;;
  *) detail+="  'cstar --version' does not start with 'cstar '"$'\n' ;;
esac
if [ -n "$detail" ]; then
  report_fail "$n" "no_legacy_alias" "$detail"
else
  report_pass "$n" "no_legacy_alias"
fi

# Extra check (i): `index.cst` is the default entry — `run`, `check` and
# `build` without a file use ./index.cst (build writes ./index); without
# ./index.cst it is a usage error (exit 2).
n=$((n + 1))
detail=""
mkdir -p "$work/idx" "$work/noidx"
cp "$valid_case" "$work/idx/index.cst"
(cd "$work/idx" && "$repo_root/$cstar" run) >"$work/idx/r.out" 2>"$work/idx/r.err"
if [ "$?" -ne 0 ] || ! cmp -s "$expected_out" "$work/idx/r.out"; then
  detail+="  'cstar run' (no file) did not run ./index.cst"$'\n'
  detail+="$(head -n 10 "$work/idx/r.err" | sed 's/^/    /')"$'\n'
fi
(cd "$work/idx" && "$repo_root/$cstar" check) >"$work/idx/c.out" 2>"$work/idx/c.err"
if [ "$?" -ne 0 ] || [ -s "$work/idx/c.out" ] || [ -s "$work/idx/c.err" ]; then
  detail+="  'cstar check' (no file) was not a silent success"$'\n'
fi
(cd "$work/idx" && "$repo_root/$cstar" build) >"$work/idx/b.out" 2>"$work/idx/b.err"
if [ ! -x "$work/idx/index" ] || ! "$work/idx/index" | cmp -s "$expected_out" -; then
  detail+="  'cstar build' (no file) did not produce a working ./index"$'\n'
  detail+="$(head -n 10 "$work/idx/b.err" | sed 's/^/    /')"$'\n'
fi
(cd "$work/noidx" && "$repo_root/$cstar" run) >"$work/noidx/r.out" 2>"$work/noidx/r.err"
noidx_exit=$?
if [ "$noidx_exit" -ne 2 ] || ! grep -F -q "index.cst does not exist" "$work/noidx/r.err"; then
  detail+="  'cstar run' without ./index.cst: expected exit 2 + message, got $noidx_exit"$'\n'
  detail+="$(head -n 3 "$work/noidx/r.err" | sed 's/^/    /')"$'\n'
fi
if [ -n "$detail" ]; then
  report_fail "$n" "index_entry" "$detail"
else
  report_pass "$n" "index_entry"
fi

# Extra check (j): module search roots — $CSTAR_PATH is searched; the legacy
# $PENTEST_PATH is ignored (removed in cstar 0.4), and so are `.pen`, `.pent`
# and `__init__.pen` modules: only `<rel>.cst` and `<rel>/__init__.cst` count.
n=$((n + 1))
detail=""
mkdir -p "$work/mp/via_cstar" "$work/mp/via_pentest" "$work/mp/legacy/pkg"
printf 'tag():\n    return "cstar"\n' >"$work/mp/via_cstar/mpmod.cst"
printf 'tag():\n    return "pentest"\n' >"$work/mp/via_pentest/mpmod.cst"
printf 'import mpmod\nprint(mpmod.tag())\n' >"$work/mp/main.cst"
mp1="$(CSTAR_PATH="$work/mp/via_cstar" "$cstar" run "$work/mp/main.cst" 2>&1)"
mp2="$(PENTEST_PATH="$work/mp/via_pentest" "$cstar" run "$work/mp/main.cst" 2>&1)"
mp2_exit=$?
[ "$mp1" = "cstar" ] || detail+="  CSTAR_PATH import: expected 'cstar', got '$mp1'"$'\n'
case "$mp2" in
  *"cannot find module 'mpmod'"*) [ "$mp2_exit" -eq 1 ] ||
    detail+="  PENTEST_PATH import: expected exit 1, got $mp2_exit"$'\n' ;;
  *) detail+="  PENTEST_PATH must be ignored: got '$mp2'"$'\n' ;;
esac
printf 'tag():\n    return "legacy"\n' >"$work/mp/legacy/lmod.pen"
printf 'tag():\n    return "legacy"\n' >"$work/mp/legacy/lmod2.pent"
printf 'tag():\n    return "legacy"\n' >"$work/mp/legacy/pkg/__init__.pen"
for mp_mod in lmod lmod2 pkg; do
  printf 'import %s\nprint(%s.tag())\n' "$mp_mod" "$mp_mod" >"$work/mp/legacy/m_$mp_mod.cst"
  mp_out="$("$cstar" check "$work/mp/legacy/m_$mp_mod.cst" 2>&1)"
  mp_exit=$?
  case "$mp_out" in
    *"cannot find module '$mp_mod'"*) [ "$mp_exit" -eq 1 ] ||
      detail+="  legacy module $mp_mod: expected exit 1, got $mp_exit"$'\n' ;;
    *) detail+="  legacy module $mp_mod must not be found: got '$mp_out' (exit $mp_exit)"$'\n' ;;
  esac
done
if [ -n "$detail" ]; then
  report_fail "$n" "module_path" "$detail"
else
  report_pass "$n" "module_path"
fi

# Extra check (k): the in-place text append (codegen analyze_text_cats) fires
# for a function that builds text and returns it, and stays off when an
# alias of the text outlives a later append (known issue #9). The driver
# deletes gen.c after linking, so a clang shim copies it out.
n=$((n + 1))
detail=""
real_clang="$(command -v clang)"
mkdir -p "$work/tb/shim"
printf '#!/bin/sh\nfor a in "$@"; do case "$a" in */gen.c) cp "$a" "$TB_GENC" ;; esac; done\nexec "%s" "$@"\n' \
  "$real_clang" >"$work/tb/shim/clang"
chmod +x "$work/tb/shim/clang"
printf 'build(n):\n    s = ""\n    for i in range(n):\n        if s:\n            s += ","\n        s += str(i)\n    return s\nprint(build(3))\n' \
  >"$work/tb/grow.cst"
printf 'f(n):\n    s = ""\n    keep = ""\n    for i in range(n):\n        s += "x"\n        keep = s\n    return keep\nprint(f(3))\n' \
  >"$work/tb/alias.cst"
tb_run() {  # tb_run PROG GEN_C -> the built program's stdout
  TB_GENC="$2" PATH="$work/tb/shim:$PATH" "$cstar" build "$1" -o "$work/tb/prog" \
    >/dev/null 2>&1 && "$work/tb/prog"
}
tb1="$(tb_run "$work/tb/grow.cst" "$work/tb/grow.c")"
tb2="$(tb_run "$work/tb/alias.cst" "$work/tb/alias.c")"
[ "$tb1" = "0,1,2" ] || detail+="  build-and-return output: expected '0,1,2', got '$tb1'"$'\n'
[ "$tb2" = "xxx" ] || detail+="  alias output: expected 'xxx', got '$tb2'"$'\n'
grep -q 'cs_text_cat2(' "$work/tb/grow.c" 2>/dev/null ||
  detail+="  build-and-return did not get the in-place append (cs_text_cat2)"$'\n'
if [ ! -f "$work/tb/alias.c" ] || grep -q 'cs_text_cat2(' "$work/tb/alias.c"; then
  detail+="  an alias between appends must keep the copying append"$'\n'
fi
if [ -n "$detail" ]; then
  report_fail "$n" "text_build_grow" "$detail"
else
  report_pass "$n" "text_build_grow"
fi

# Extra check: clang -Wall says nothing about the generated C (known issue 12),
# for number variables that are set and never read, globals and locals, int and
# float, assigned on every path or not, and for larger programs. The compile
# uses the driver's own -Wno- flags (src/main.cpp kClangFlags, SPEC §10), so
# a warning about the host CPU is not taken for one about the generated C: on
# Intel Xeon 6 runners clang 18's AVX10 warning once failed this check. Where
# this clang can print that warning, each file is also checked as on such a
# CPU (-mavx512f -mavx10.1-256, as in clang_avx10_quiet).
n=$((n + 1))
detail=""
mkdir -p "$work/gw"
gw_flags=(-std=gnu11 -Wall -march=native -Wno-unknown-warning-option
  -Wno-invalid-feature-combination -fsyntax-only -Iruntime)
gw_modes=(plain)
if "$real_clang" -march=native -mavx512f -mavx10.1-256 -x c -fsyntax-only /dev/null 2>&1 |
  grep -q 'invalid feature combination'; then
  gw_modes+=(avx10)
fi
cat >"$work/gw/slots.cst" <<'EOF'
n = 0
x = 0.5
for i in range(3):
    if i > 5: n += 1
    if i > 5: x += 1.0
f(k):
    a = 0
    b = 0.5
    for i in range(k):
        if i > 5: a += 1
        if i > 5: b += 1.0
    for unused in range(k):
        print("x")
    if k > 9: late = 1
    return k
main:
    m = 0
    for j in range(2):
        m += j
    print(f(2))
EOF
for gw in "$work/gw/slots.cst" tests/cases/fn_generated_names.cst tests/cases/gc_slot_reuse.cst \
  tests/cases/fn_closure_hoist.cst tools/hpcbench/particles.cst tools/hpcbench/collatz.cst; do
  rm -f "$work/gw/gen.c"
  TB_GENC="$work/gw/gen.c" PATH="$work/tb/shim:$PATH" "$cstar" build "$gw" -o "$work/gw/prog" \
    >"$work/gw/log" 2>&1
  for gw_mode in "${gw_modes[@]}"; do
    gw_cpu=()
    [ "$gw_mode" = avx10 ] && gw_cpu=(-mavx512f -mavx10.1-256)
    gw_said="$("$real_clang" "${gw_flags[@]}" "${gw_cpu[@]}" "$work/gw/gen.c" 2>&1)" &&
      [ -z "$gw_said" ] || detail+="  $gw ($gw_mode): $(printf '%s\n' "$gw_said" | head -n 4)"$'\n'
  done
done
if [ -n "$detail" ]; then
  report_fail "$n" "generated_c_warnings" "$detail"
else
  report_pass "$n" "generated_c_warnings"
fi

# Extra check (l): a run that cannot cache leaves nothing in $TMPDIR (known
# issue #8). Without a cache the driver builds into a scratch dir, then
# unlinks the binary and the dir and execs it from an open descriptor;
# stdout, stderr and the exit code must be exactly a cached run's.
# Caching is off only when the cache dir is unusable (SPEC §10), so the
# scenarios point XDG_CACHE_HOME below a regular file: a valid case and a
# case with an uncaught runtime error; the normal cached run is the control.
n=$((n + 1))
detail=""
mkdir -p "$work/cl"
: >"$work/cl/notadir"  # a regular file, so no cache dir can be made below it
cl_run() {  # cl_run LABEL PATH XDG_CACHE_HOME CASE_BASE
  local label="$1" tc="$4" t code want=0 left line
  t="$(mktemp -d "$work/cl/tmp.XXXXXX")"
  PATH="$2" TMPDIR="$t" XDG_CACHE_HOME="$3" \
    "$cstar" run "$tc.cst" </dev/null >"$t.out" 2>"$t.err"
  code=$?
  [ -f "$tc.exit" ] && want="$(tr -d '[:space:]' <"$tc.exit")"
  [ "$code" -eq "$want" ] || detail+="  $label: exit $code, expected $want"$'\n'
  cmp -s "$tc.out" "$t.out" || detail+="  $label: stdout differs from $tc.out"$'\n'
  if [ -f "$tc.err" ]; then
    while IFS= read -r line || [ -n "$line" ]; do
      [ -z "$line" ] && continue
      grep -F -q -- "$line" "$t.err" || detail+="  $label: stderr lacks: $line"$'\n'
    done <"$tc.err"
  elif [ -s "$t.err" ]; then
    detail+="  $label: unexpected stderr: $(head -n 3 "$t.err")"$'\n'
  fi
  left="$(cd "$t" && find . -mindepth 1 | head -n 5 | tr '\n' ' ')"
  [ -z "$left" ] || detail+="  $label: left behind in TMPDIR: $left"$'\n'
}
cl_run "unusable cache dir" "$PATH" "$work/cl/notadir/x" "${valid_case%.cst}"
cl_run "unusable cache dir, runtime error" "$PATH" "$work/cl/notadir/x" "tests/cases/rt_div_zero"
cl_run "cached run (control)" "$PATH" "$work/cl/c3" "${valid_case%.cst}"
if [ -n "$detail" ]; then
  report_fail "$n" "cacheless_cleanup" "$detail"
else
  report_pass "$n" "cacheless_cleanup"
fi

# Extra check: runs that start at the same moment on a program that is not in
# the cache yet all run it, and leave one file in the cache (SPEC §10; known
# issue 15). The old driver failed in most rounds.
n=$((n + 1))
detail=""
mkdir -p "$work/same"
echo 'print("warm")' >"$work/same/p.cst"
XDG_CACHE_HOME="$work/same/cache" "$cstar" run "$work/same/p.cst" >/dev/null 2>&1
for round in 1 2 3 4 5 6; do
  echo "print($round)" >"$work/same/p.cst"
  same_pids=""
  for k in 1 2 3; do
    XDG_CACHE_HOME="$work/same/cache" "$cstar" run "$work/same/p.cst" \
      </dev/null >"$work/same/$k" 2>&1 &
    same_pids+=" $!"
  done
  # shellcheck disable=SC2086
  wait $same_pids
  for k in 1 2 3; do
    [ "$(cat "$work/same/$k")" = "$round" ] ||
      detail+="  round $round: $(head -n 2 "$work/same/$k")"$'\n'
  done
done
same_left="$(ls "$work/same/cache/cstar" | grep -vc '^rt-')"
[ "$same_left" -eq 7 ] || detail+="  $same_left files for 7 programs in the cache"$'\n'
if [ -n "$detail" ]; then
  report_fail "$n" "run_same_time" "$detail"
else
  report_pass "$n" "run_same_time"
fi

# Extra check (m): the built-in SHA-256 that keys the run cache
# (src/sha256.cpp, SPEC §10). The unit test checks the FIPS 180-4 vectors
# and streaming; then its digests are compared with `sha256sum` (when the
# test machine has it) for random buffers of every length 0-300 and a few
# sizes around 64 KiB and 1 MiB, covering every padding/block boundary.
n=$((n + 1))
detail=""
mkdir -p "$work/sha"
if clang++ -std=c++17 -O2 -Isrc -o "$work/sha/t" tests/unit/sha256_test.cpp \
     src/sha256.cpp 2>"$work/sha/cc.err"; then
  if ! "$work/sha/t" >"$work/sha/vec.out" 2>&1; then
    detail+="$(head -n 10 "$work/sha/vec.out" | sed 's/^/  /')"$'\n'
  fi
  if command -v sha256sum >/dev/null 2>&1; then
    head -c 1048577 /dev/urandom >"$work/sha/pool"
    for len in $(seq 0 300) 65535 65536 65537 1048575 1048576 1048577; do
      head -c "$len" "$work/sha/pool" >"$work/sha/buf"
      want="$(sha256sum <"$work/sha/buf" | cut -c1-64)"
      got="$("$work/sha/t" --file "$work/sha/buf")"
      if [ "$want" != "$got" ]; then
        detail+="  length $len: sha256sum $want, built-in $got"$'\n'
        break
      fi
    done
  fi
else
  detail+="  could not build the unit test:"$'\n'
  detail+="$(head -n 10 "$work/sha/cc.err" | sed 's/^/    /')"$'\n'
fi
if [ -n "$detail" ]; then
  report_fail "$n" "sha256_builtin" "$detail"
else
  report_pass "$n" "sha256_builtin"
fi

# Extra check (o): http_local — the HTTP builtins against a local echo server
# (tests/http/echo_server.py, 127.0.0.1, a free port). The client
# (tests/http/client.cst.in) must print exactly tests/http/expected.out — the
# same file tests/run_tests_windows.sh holds WinHTTP to (SPEC §5.11.8). Data
# is piped into the program's stdin: a None body must never send it.
n=$((n + 1))
detail=""
if command -v python3 >/dev/null 2>&1; then
  python3 -u tests/http/echo_server.py >"$work/http.port" 2>"$work/http.srv" &
  http_pid=$!
  http_port=""
  for _ in $(seq 1 100); do
    http_port="$(sed -n 's/^PORT //p' "$work/http.port" 2>/dev/null)"
    [ -n "$http_port" ] && break
    kill -0 "$http_pid" 2>/dev/null || break
    sleep 0.05
  done
  if [ -n "$http_port" ]; then
    sed "s|@BASE@|http://127.0.0.1:$http_port|" tests/http/client.cst.in \
      >"$work/http_client.cst"
    printf 'stdin data must not be sent\n' |
      "$cstar" run "$work/http_client.cst" >"$work/http.out" 2>"$work/http.err"
    http_rc=$?
    [ "$http_rc" -eq 0 ] || detail+="  exit code $http_rc"$'\n'
    if ! cmp -s tests/http/expected.out "$work/http.out"; then
      detail+="  output differs from tests/http/expected.out:"$'\n'
      detail+="$(diff -u tests/http/expected.out "$work/http.out" | head -n 20 | sed 's/^/    /')"$'\n'
    fi
    [ -s "$work/http.err" ] && detail+="  stderr: $(head -n 3 "$work/http.err")"$'\n'
  else
    detail+="  the echo server did not start: $(head -n 3 "$work/http.srv")"$'\n'
  fi
  kill "$http_pid" 2>/dev/null
  wait "$http_pid" 2>/dev/null
  http_pid=""
else
  detail+="  python3 not found (the local HTTP server needs it)"$'\n'
fi
if [ -n "$detail" ]; then
  report_fail "$n" "http_local" "$detail"
else
  report_pass "$n" "http_local"
fi

# Extra check (o2): tcp_python — the TCP builtins against Python's socket
# module (tests/tcp/peer.py), 4 MiB each way on 127.0.0.1 (SPEC §5.11.12):
# the cstar client (tests/tcp/client.cst) against a Python echo server, then
# a Python client against the cstar echo server (tests/tcp/server.cst, which
# writes its port to a file). Every side gives up after 20 seconds.
n=$((n + 1))
detail=""
if command -v python3 >/dev/null 2>&1; then
  python3 -u tests/tcp/peer.py server >"$work/tcp.py.out" 2>"$work/tcp.py.err" &
  tcp_pid=$!
  tcp_port=""
  for _ in $(seq 1 100); do
    tcp_port="$(sed -n 's/^PORT //p' "$work/tcp.py.out" 2>/dev/null)"
    [ -n "$tcp_port" ] && break
    kill -0 "$tcp_pid" 2>/dev/null || break
    sleep 0.05
  done
  if [ -n "$tcp_port" ]; then
    "$cstar" run tests/tcp/client.cst "$tcp_port" >"$work/tcp.c.out" 2>"$work/tcp.c.err"
    tcp_rc=$?
    wait "$tcp_pid" 2>/dev/null
    [ "$tcp_rc" -eq 0 ] || detail+="  cstar client: exit code $tcp_rc"$'\n'
    [ "$(cat "$work/tcp.c.out")" = "cstar client 4194304 True" ] ||
      detail+="  cstar client printed: $(head -n 3 "$work/tcp.c.out")"$'\n'
    [ -s "$work/tcp.c.err" ] && detail+="  cstar client stderr: $(head -n 3 "$work/tcp.c.err")"$'\n'
    grep -qx 'python server 4194304' "$work/tcp.py.out" ||
      detail+="  python server: $(tail -n 3 "$work/tcp.py.out" "$work/tcp.py.err")"$'\n'
  else
    kill "$tcp_pid" 2>/dev/null
    wait "$tcp_pid" 2>/dev/null
    detail+="  the Python server did not start: $(head -n 3 "$work/tcp.py.err")"$'\n'
  fi
  tcp_pid=""
  rm -f "$work/tcp.port"
  "$cstar" run tests/tcp/server.cst "$work/tcp.port" >"$work/tcp.s.out" 2>"$work/tcp.s.err" &
  tcp_pid=$!
  tcp_port=""
  for _ in $(seq 1 400); do
    tcp_port="$(head -n 1 "$work/tcp.port" 2>/dev/null)"
    [ -n "$tcp_port" ] && break
    kill -0 "$tcp_pid" 2>/dev/null || break
    sleep 0.05
  done
  if [ -n "$tcp_port" ]; then
    py_out="$(python3 tests/tcp/peer.py client "$tcp_port" 2>&1)"
    [ "$py_out" = "python client 4194304 True" ] ||
      detail+="  python client printed: $(printf '%s\n' "$py_out" | tail -n 3)"$'\n'
    wait "$tcp_pid"
    tcp_rc=$?
    [ "$tcp_rc" -eq 0 ] || detail+="  cstar server: exit code $tcp_rc"$'\n'
    [ "$(cat "$work/tcp.s.out")" = "cstar server 4194304" ] ||
      detail+="  cstar server printed: $(head -n 3 "$work/tcp.s.out")"$'\n'
    [ -s "$work/tcp.s.err" ] && detail+="  cstar server stderr: $(head -n 3 "$work/tcp.s.err")"$'\n'
  else
    kill "$tcp_pid" 2>/dev/null
    wait "$tcp_pid" 2>/dev/null
    detail+="  the cstar server did not start: $(head -n 3 "$work/tcp.s.err")"$'\n'
  fi
  tcp_pid=""
else
  detail+="  python3 not found (the Python peer needs it)"$'\n'
fi
if [ -n "$detail" ]; then
  report_fail "$n" "tcp_python" "$detail"
else
  report_pass "$n" "tcp_python"
fi

# Extra check (o3): loop_python — the event loop against 50 concurrent
# clients (SPEC §5.11.13): tests/loop/server.cst echoes on the loop and writes
# its port to a file; tests/loop/clients.py connects 50 threads at once, each
# sending 64 KiB in random pieces, and prints "50 ok" only when every echo
# matches. The server gives up after 20 seconds and is killed in every branch.
n=$((n + 1))
detail=""
if command -v python3 >/dev/null 2>&1; then
  rm -f "$work/loop.port"
  "$cstar" run tests/loop/server.cst "$work/loop.port" >"$work/loop.s.out" 2>"$work/loop.s.err" &
  loop_pid=$!
  loop_port=""
  for _ in $(seq 1 400); do
    loop_port="$(head -n 1 "$work/loop.port" 2>/dev/null)"
    [ -n "$loop_port" ] && break
    kill -0 "$loop_pid" 2>/dev/null || break
    sleep 0.05
  done
  if [ -n "$loop_port" ]; then
    py_out="$(python3 tests/loop/clients.py "$loop_port" 2>&1)"
    [ "$py_out" = "50 ok" ] ||
      detail+="  python clients printed: $(printf '%s\n' "$py_out" | head -n 5)"$'\n'
    wait "$loop_pid"
    loop_rc=$?
    [ "$loop_rc" -eq 0 ] || detail+="  cstar server: exit code $loop_rc"$'\n'
    [ "$(cat "$work/loop.s.out")" = "cstar loop server 50 3276800" ] ||
      detail+="  cstar server printed: $(head -n 3 "$work/loop.s.out")"$'\n'
    [ -s "$work/loop.s.err" ] && detail+="  cstar server stderr: $(head -n 3 "$work/loop.s.err")"$'\n'
  else
    detail+="  the cstar server did not start: $(head -n 3 "$work/loop.s.err")"$'\n'
  fi
  kill "$loop_pid" 2>/dev/null
  wait "$loop_pid" 2>/dev/null
  loop_pid=""
else
  detail+="  python3 not found (the Python clients need it)"$'\n'
fi
if [ -n "$detail" ]; then
  report_fail "$n" "loop_python" "$detail"
else
  report_pass "$n" "loop_python"
fi

# Extra check (o4): http_python — the HTTP server against Python's
# http.client (SPEC §5.11.14): tests/httpserver/server.cst serves an
# http_app and writes its port to a file; tests/httpserver/client.py makes
# 1 000 requests on 20 keep-alive connections and runs a fixed script of
# edge cases over http.client and raw sockets, then the static files of
# $work/hs.www (mounted at /static; the client writes them with a fixed
# time and checks Last-Modified, 304, links and an unreadable file),
# comparing every status, header and body, and prints "http ok" only when
# all match. The server
# stops after GET /stop (one handler raises on purpose: its line is the only
# stderr), gives up after 20 seconds and is killed in every branch.
n=$((n + 1))
detail=""
if command -v python3 >/dev/null 2>&1; then
  rm -rf "$work/hs.port" "$work/hs.www"
  mkdir "$work/hs.www"
  "$cstar" run tests/httpserver/server.cst "$work/hs.port" "$work/hs.www" >"$work/hs.s.out" 2>"$work/hs.s.err" &
  hs_pid=$!
  hs_port=""
  for _ in $(seq 1 400); do
    hs_port="$(head -n 1 "$work/hs.port" 2>/dev/null)"
    [ -n "$hs_port" ] && break
    kill -0 "$hs_pid" 2>/dev/null || break
    sleep 0.05
  done
  if [ -n "$hs_port" ]; then
    py_out="$(python3 tests/httpserver/client.py "$hs_port" "$work/hs.www" 2>&1)"
    [ "$py_out" = "http ok" ] ||
      detail+="  python client printed: $(printf '%s\n' "$py_out" | head -n 8)"$'\n'
    wait "$hs_pid"
    hs_rc=$?
    [ "$hs_rc" -eq 0 ] || detail+="  cstar server: exit code $hs_rc"$'\n'
    [ "$(cat "$work/hs.s.out")" = "cstar http server 1008" ] ||
      detail+="  cstar server printed: $(head -n 3 "$work/hs.s.out")"$'\n'
    [ "$(cat "$work/hs.s.err")" = "tests/httpserver/server.cst:26: runtime error: boom from the client" ] ||
      detail+="  cstar server stderr: $(head -n 3 "$work/hs.s.err")"$'\n'
  else
    detail+="  the cstar server did not start: $(head -n 3 "$work/hs.s.err")"$'\n'
  fi
  kill "$hs_pid" 2>/dev/null
  wait "$hs_pid" 2>/dev/null
  hs_pid=""
else
  detail+="  python3 not found (the Python client needs it)"$'\n'
fi
if [ -n "$detail" ]; then
  report_fail "$n" "http_python" "$detail"
else
  report_pass "$n" "http_python"
fi

# Extra check (p): argenv — args() and env() with real program arguments and
# environment variables (SPEC §5.11.10). tests/argenv/probe.cst must print
# exactly tests/argenv/expected.out — the file tests/run_tests_windows.sh
# holds cstar.exe to — through `run` and through a `build` executable. The
# arguments include a space, an empty one, option-like ones and non-ASCII;
# the variables a non-ASCII value and an empty value.
n=$((n + 1))
detail=""
argenv_args=(a "b c" "" -x --help "héllo")
CSTAR_T1="héllo wörld" CSTAR_T2="" \
  "$cstar" run tests/argenv/probe.cst "${argenv_args[@]}" \
  >"$work/argenv.run" 2>"$work/argenv.err"
rc=$?
[ "$rc" -eq 0 ] || detail+="  run: exit $rc: $(head -n 3 "$work/argenv.err")"$'\n'
if ! cmp -s tests/argenv/expected.out "$work/argenv.run"; then
  detail+="  run: output differs from tests/argenv/expected.out:"$'\n'
  detail+="$(diff -u tests/argenv/expected.out "$work/argenv.run" | head -n 20 | sed 's/^/    /')"$'\n'
fi
if "$cstar" build tests/argenv/probe.cst -o "$work/argenv_probe" 2>"$work/argenv.berr"; then
  CSTAR_T1="héllo wörld" CSTAR_T2="" \
    "$work/argenv_probe" "${argenv_args[@]}" >"$work/argenv.built" 2>&1
  cmp -s tests/argenv/expected.out "$work/argenv.built" ||
    detail+="  build: the executable's output differs from tests/argenv/expected.out"$'\n'
else
  detail+="  build failed: $(head -n 3 "$work/argenv.berr")"$'\n'
fi
if [ -n "$detail" ]; then
  report_fail "$n" "argenv" "$detail"
else
  report_pass "$n" "argenv"
fi

# Extra check (q): local C headers key the run cache (SPEC §15.3). A program
# whose cfunc reads a macro from a local header that it reaches through a
# nested `#include "inner.h"` is run, then the inner header is edited, then
# the outer one: each edit must recompile and change the output, and an
# unchanged rerun must give the same output again (from the cache).
n=$((n + 1))
detail=""
hc="$work/header_cache"
mkdir -p "$hc/cache"
printf '#include "inner.h"\n#define OUTER 1\n' >"$hc/outer.h"
printf '#define INNER 10\n' >"$hc/inner.h"
printf 'cinclude "outer.h"\ncfunc v() -> int:\n    return INNER + OUTER;\nprint(v())\n' >"$hc/prog.cst"
hc_run() {  # hc_run EXPECTED LABEL
  local got
  got="$(XDG_CACHE_HOME="$hc/cache" "$cstar" run "$hc/prog.cst" 2>"$hc/err")"
  if [ "$got" != "$1" ]; then
    detail+="  $2: expected '$1', got '$got'"$'\n'
    detail+="$(head -n 5 "$hc/err" | sed 's/^/    /')"$'\n'
  fi
}
hc_run 11 "first run"
hc_run 11 "unchanged rerun"
printf '#define INNER 20\n' >"$hc/inner.h"
hc_run 21 "after editing the nested header"
printf '#include "inner.h"\n#define OUTER 5\n' >"$hc/outer.h"
hc_run 25 "after editing the named header"
hc_entries="$(find "$hc/cache" -name '*.bin' | wc -l | tr -d ' ')"
[ "$hc_entries" = 3 ] || detail+="  expected 3 cached programs, found $hc_entries"$'\n'
if [ -n "$detail" ]; then
  report_fail "$n" "header_cache" "$detail"
else
  report_pass "$n" "header_cache"
fi

# Extra check (r): the run cache keys on the entry path as given (SPEC §14.7).
# The same text, failing at line 2, is run as `t.cst` and then as `a/t.cst`
# from one folder: each run must print its own path (the 12-02 driver reused
# the first program and printed `t.cst` for both). Rerunning both must then
# be cache hits: no cached program is written again.
n=$((n + 1))
detail=""
sp="$work/source_path_cache"
mkdir -p "$sp/a" "$sp/cache"
printf 'print("start")\nx = 1 / 0\n' >"$sp/t.cst"
cp "$sp/t.cst" "$sp/a/t.cst"
sp_run() {  # sp_run PATH-AS-GIVEN LABEL
  local first
  (cd "$sp" && XDG_CACHE_HOME="$sp/cache" "$repo_root/$cstar" run "$1") \
    >"$sp/out" 2>"$sp/err"
  first="$(head -n 1 "$sp/err")"
  if [ "$first" != "$1:2: runtime error: division by zero" ]; then
    detail+="  $2: expected '$1:2: runtime error: division by zero', got '$first'"$'\n'
  fi
}
sp_run t.cst "t.cst"
sp_run a/t.cst "a/t.cst after t.cst"
touch "$sp/marker"
sp_run t.cst "t.cst again"
sp_run a/t.cst "a/t.cst again"
sp_entries="$(find "$sp/cache" -name '*.bin' | wc -l | tr -d ' ')"
[ "$sp_entries" = 2 ] || detail+="  expected 2 cached programs, found $sp_entries"$'\n'
sp_newer="$(find "$sp/cache" -name '*.bin' -newer "$sp/marker" | wc -l | tr -d ' ')"
[ "$sp_newer" = 0 ] || detail+="  the reruns recompiled ($sp_newer cached programs written again)"$'\n'
if [ -n "$detail" ]; then
  report_fail "$n" "source_path_cache" "$detail"
else
  report_pass "$n" "source_path_cache"
fi

# Extra check (s): a relative extern library path is resolved when the program
# is compiled and keys the run cache (SPEC §14.7, §15.4). The same prog.cst
# text sits in two folders, each next to its own build of the test library
# (cst_tag() 1 and 2); `cstar run prog.cst` from each folder must print that
# folder's tag, every time. A `build` in the first folder, run from /, must
# still load the first folder's library.
n=$((n + 1))
detail=""
ec="$work/extern_cache"
mkdir -p "$ec/cache"
for t in 1 2; do
  mkdir -p "$ec/f$t"
  if ! CST_TAG=$t bash tests/ffi/build.sh "$ec/f$t" 2>"$ec/lib.err"; then
    detail+="  cannot build the tag $t library: $(head -n 3 "$ec/lib.err")"$'\n'
  fi
  printf 'extern "./libcstest.so", "./cstest.dll":\n    cst_tag() -> i32\nprint(cst_tag())\n' \
    >"$ec/f$t/prog.cst"
done
for t in 1 2 1 2; do
  got="$(cd "$ec/f$t" && XDG_CACHE_HOME="$ec/cache" "$repo_root/$cstar" run prog.cst 2>&1)"
  [ "$got" = "$t" ] || detail+="  run in f$t: expected '$t', got '$got'"$'\n'
done
ec_entries="$(find "$ec/cache" -name '*.bin' | wc -l | tr -d ' ')"
[ "$ec_entries" = 2 ] || detail+="  expected 2 cached programs, found $ec_entries"$'\n'
if (cd "$ec/f1" && "$repo_root/$cstar" build prog.cst -o "$ec/prog1") 2>"$ec/build.err"; then
  got="$(cd / && "$ec/prog1" 2>&1)"
  [ "$got" = 1 ] || detail+="  the built program, run from /: expected '1', got '$got'"$'\n'
else
  detail+="  build failed: $(head -n 3 "$ec/build.err")"$'\n'
fi
if [ -n "$detail" ]; then
  report_fail "$n" "extern_cache" "$detail"
else
  report_pass "$n" "extern_cache"
fi

# Extra check (t): a failed load is retried at the next call (SPEC §15.4). The
# program calls an extern on ./libr.so, which does not exist yet (OSError),
# copies the test library there itself, and calls again.
n=$((n + 1))
detail=""
xr="$work/extern_retry"
mkdir -p "$xr"
cat >"$xr/prog.cst" <<'EOF'
extern "./libr.so", "./r.dll":
    cst_i32(x: i32) -> i32

try:
    print(cst_i32(1))
except OSError as e:
    print("first:", e.message[:31])
src = open(args()[0], "rb")
data = src.read()
src.close()
dst = open(args()[1], "wb")
dst.write(data)
dst.close()
print("second:", cst_i32(2))
EOF
got="$("$cstar" run "$xr/prog.cst" "$repo_root/tests/cases/lib/ffi/libcstest.so" "$xr/libr.so" 2>&1)"
want="first: cannot load library './libr.so'"$'\n'"second: 2"
[ "$got" = "$want" ] || detail+="  expected:"$'\n'"$want"$'\n'"  got:"$'\n'"$got"$'\n'
if [ -n "$detail" ]; then
  report_fail "$n" "extern_retry" "$detail"
else
  report_pass "$n" "extern_retry"
fi

# Extra checks (u)-(w): another process's memory (SPEC §15.6). The target
# (tests/procmem/target.c, built with clang) prints its pid and the address of
# an int64 holding 0x1122334455667788, then waits for a line on stdin; the
# reader is tests/procmem/peek.cst, built with cstar.
#   procmem_other:  the target allows any reader (PR_SET_PTRACER_ANY, which
#                   Yama's ptrace_scope = 1 needs for a non-descendant); peek
#                   reads the bytes, writes 42, and the target reports 42.
#   procmem_denied: the target allows nothing; as root peek runs as nobody
#                   (setpriv), otherwise ptrace_scope >= 1 refuses it. Where
#                   nothing would refuse it (a non-root user, ptrace_scope 0)
#                   the check is skipped.
#   procmem_gone:   the target has exited and been waited for.
pm="$work/procmem"
mkdir -p "$pm"
pm_setup=""
clang -std=c11 -O2 -Wall -Wextra -Werror tests/procmem/target.c -o "$pm/target" \
  2>"$pm/cc.err" || pm_setup+="  cannot build tests/procmem/target.c: $(head -n 3 "$pm/cc.err")"$'\n'
"$cstar" build tests/procmem/peek.cst -o "$pm/peek" 2>"$pm/b.err" ||
  pm_setup+="  cannot build tests/procmem/peek.cst: $(head -n 3 "$pm/b.err")"$'\n'
pm_tpid=""
pm_taddr=""
pm_start() {  # pm_start [allow] — the target; its stdin is a pipe whose
              # writer sends one line once $pm/go exists (at most 60 s)
  rm -f "$pm/go" "$pm/t.out"
  { for _ in $(seq 1 1200); do [ -f "$pm/go" ] && break; sleep 0.05; done; echo go; } |
    "$pm/target" "$@" >"$pm/t.out" 2>&1 &
  pm_proc=$!
  pm_tpid=""
  pm_taddr=""
  for _ in $(seq 1 100); do
    read -r pm_tpid pm_taddr <"$pm/t.out" 2>/dev/null
    [ -n "$pm_taddr" ] && break
    sleep 0.05
  done
}
pm_stop() {  # pm_stop — one line to the target, then wait for it
  touch "$pm/go"
  wait "$pm_proc" 2>/dev/null
  pm_proc=""
}

n=$((n + 1))
detail="$pm_setup"
if [ -z "$detail" ]; then
  pm_start allow
  if [ -z "$pm_taddr" ]; then
    detail+="  the target did not start: $(head -n 3 "$pm/t.out")"$'\n'
  else
    got="$("$pm/peek" rw "$pm_tpid" "$pm_taddr" 2>&1)"
    want="[136, 119, 102, 85, 68, 51, 34, 17]"$'\n'"[42, 0, 0, 0, 0, 0, 0, 0]"$'\n'"ok"
    [ "$got" = "$want" ] || detail+="  peek rw: expected:"$'\n'"$want"$'\n'"  got:"$'\n'"$got"$'\n'
  fi
  pm_stop
  got="$(sed -n 2p "$pm/t.out")"
  [ "$got" = 42 ] || detail+="  the target holds '$got' afterwards, expected 42"$'\n'
fi
if [ -n "$detail" ]; then
  report_fail "$n" "procmem_other" "$detail"
else
  report_pass "$n" "procmem_other"
fi

n=$((n + 1))
detail="$pm_setup"
pm_skip=""
pm_as=()
if [ "$(id -u)" = 0 ]; then
  if command -v setpriv >/dev/null 2>&1; then
    pm_as=(setpriv --reuid=65534 --regid=65534 --clear-groups)
    chmod o+x "$work"
    chmod 755 "$pm"
  else
    pm_skip="running as root and setpriv is missing"
  fi
elif [ "$(cat /proc/sys/kernel/yama/ptrace_scope 2>/dev/null || echo 0)" = 0 ]; then
  pm_skip="ptrace_scope is 0 and this user may read its own processes"
fi
if [ -n "$pm_skip" ] && [ -z "$detail" ]; then
  report_skip "$n" "procmem_denied" "$pm_skip"
else
  if [ -z "$detail" ]; then
    pm_start
    if [ -z "$pm_taddr" ]; then
      detail+="  the target did not start: $(head -n 3 "$pm/t.out")"$'\n'
    else
      got="$("${pm_as[@]}" "$pm/peek" open "$pm_tpid" 2>&1)"
      want="permission denied for process PID"
      [ "$got" = "$want" ] || detail+="  peek open: expected '$want', got '$got'"$'\n'
    fi
    pm_stop
  fi
  if [ -n "$detail" ]; then
    report_fail "$n" "procmem_denied" "$detail"
  else
    report_pass "$n" "procmem_denied"
  fi
fi

n=$((n + 1))
detail="$pm_setup"
if [ -z "$detail" ]; then
  "$pm/target" </dev/null >"$pm/gone.out" 2>&1
  read -r pm_tpid pm_taddr <"$pm/gone.out"
  if [ -z "${pm_taddr:-}" ]; then
    detail+="  the target did not run: $(head -n 3 "$pm/gone.out")"$'\n'
  else
    got="$("$pm/peek" gone "$pm_tpid" "$pm_taddr" 2>&1)"
    want="no process with id PID"
    [ "$got" = "$want" ] || detail+="  peek gone: expected '$want', got '$got'"$'\n'
  fi
fi
if [ -n "$detail" ]; then
  report_fail "$n" "procmem_gone" "$detail"
else
  report_pass "$n" "procmem_gone"
fi

# Extra check (x): clang_avx10_quiet — no compile prints a warning about the
# host CPU (SPEC §10). With -march=native, clang 18 warns "invalid feature
# combination" on every compile when the CPU reports AVX10 next to AVX-512
# (Intel Xeon 6), which turned the v0.4.0 tag's CI build red. A clang shim
# makes any x86-64 host look like that (-mavx512f -mavx10.1-256 after the
# driver's flags), and `cstar build` must stay silent. It builds without
# running: the code may use AVX-512. A clang that cannot print this warning at
# all (clang 14 has no AVX10) passes without the build.
n=$((n + 1))
detail=""
av="$work/avx10"
mkdir -p "$av/shim" "$av/cache"
printf '#!/bin/sh\nexec "%s" "$@" -mavx512f -mavx10.1-256\n' "$(command -v clang)" >"$av/shim/clang"
chmod +x "$av/shim/clang"
av_note=""
if "$av/shim/clang" -march=native -x c -c /dev/null -o /dev/null 2>&1 |
  grep -q 'invalid feature combination'; then
  XDG_CACHE_HOME="$av/cache" PATH="$av/shim:$PATH" \
    "$cstar" build "$valid_case" -o "$av/prog" >"$av/out" 2>"$av/err"
  rc=$?
  [ "$rc" -eq 0 ] || detail+="  cstar build: exit $rc"$'\n'
  [ -s "$av/err" ] && detail+="  cstar build printed: $(head -n 3 "$av/err")"$'\n'
else
  av_note=" (this clang has no AVX10 feature warning)"
fi
if [ -n "$detail" ]; then
  report_fail "$n" "clang_avx10_quiet" "$detail"
else
  report_pass "$n" "clang_avx10_quiet$av_note"
fi

# Background programs (SPEC §10.1): the results of tests/pm/run.sh, which was
# started before the cases.
if [ -n "$bg_missing" ]; then
  n=$((n + 1))
  report_skip "$n" "pm" "needs$bg_missing"
else
  wait "$bg_proc"
  bg_proc=""
  bg_seen=0
  bg_failed=""
  bg_detail=""
  while IFS= read -r line || [ -n "$line" ]; do
    case "$line" in
      "PASS "* | "FAIL "*)
        if [ -n "$bg_failed" ]; then
          n=$((n + 1))
          report_fail "$n" "$bg_failed" "$bg_detail"
        fi
        bg_seen=$((bg_seen + 1))
        bg_failed=""
        bg_detail=""
        if [ "${line%% *}" = PASS ]; then
          n=$((n + 1))
          report_pass "$n" "${line#PASS }"
        else
          bg_failed="${line#FAIL }"
        fi
        ;;
      *) bg_detail+="$line"$'\n' ;;
    esac
  done <"$work/pm.txt"
  if [ -n "$bg_failed" ]; then
    n=$((n + 1))
    report_fail "$n" "$bg_failed" "$bg_detail"
  fi
  if [ "$bg_seen" -ne 12 ]; then
    n=$((n + 1))
    report_fail "$n" "pm" "$bg_seen results instead of 12:"$'\n'"$(cat "$work/pm.txt")"
  fi
fi

# Packages: the results of tests/pkg/run.sh.
wait "$pkg_proc"
pkg_proc=""
for c in $pkg_checks; do
  n=$((n + 1))
  if [ -f "$work/pkg/$c.skip" ]; then
    report_skip "$n" "$c" "$(cat "$work/pkg/$c.skip")"
    continue
  fi
  detail="$(cat "$work/pkg/$c.detail" 2>/dev/null || {
    echo "  no result:"
    tail -n 5 "$work/pkg.txt"
  })"
  if [ -n "$detail" ]; then
    report_fail "$n" "$c" "$detail"
  else
    report_pass "$n" "$c"
  fi
done

echo "passed: $pass failed: $fail"
if [ "$skip" -gt 0 ]; then
  echo "skipped: $skip"
  if [ "${CI:-}" = true ]; then
    echo "error: $skip check(s) skipped; CI must run every check"
    exit 1
  fi
fi
if [ "$fail" -gt 0 ]; then
  echo "failed cases:"
  i=0
  while [ "$i" -lt "${#failure_names[@]}" ]; do
    echo "  ${failure_names[$i]}"
    i=$((i + 1))
  done
  exit 1
fi
exit 0
