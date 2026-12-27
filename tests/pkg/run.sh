#!/usr/bin/env bash
# Packages (SPEC §16.2 to §16.7), on Linux and Windows.
#
#   bash tests/pkg/run.sh WORKDIR CHECK...
#
# Called by tests/run_tests.sh, which sets CSTAR_BIN to the driver, and by
# tests/run_tests_windows.sh, from WSL or Git Bash, whose win_cstar function it
# uses. They are not cases, because they need several folders and a current
# folder. Each check works in WORKDIR/CHECK and writes its problems to
# WORKDIR/CHECK.detail, which is empty when it passed. The checks run at the
# same time. All paths given to cstar are relative, so they mean the same to a
# Windows program.
#   pkg_path       imports from packages: run, build, check, start, from other
#                  folders, a package inside the project, an edited package
#   pkg_errors     every message of §16.3, with its line and column
#   pkg_isolation  what a package and a project can't reach; the search order
#   pkg_owner      another user's cstar.toml or cstar.lock is refused (Linux; root
#                  or sudo)
#   pkg_lock       packages from git, put in place by install.py: imports, a
#                  cached program, cstar.lock with CRLF; git is never started
#   pkg_changed    a changed, missing, added or linked file of such a package
#   pkg_lock_errors  every message of §16.6, and one name in two places
#   pkg_install, pkg_versions, pkg_hostile, pkg_install_errors  `cstar install`
#                  (git_checks.sh)
#   pkg_add, pkg_add_errors  `cstar add` (git_checks.sh)
work="$(cd "$1" && pwd)"
shift
unset CSTAR_PATH CSTAR_PROJECT
if [ -z "${CSTAR_BIN:-}" ]; then
  windows=1
  # From WSL, variables reach a Windows program only when they are named here.
  export WSLENV="${WSLENV:-}:CSTAR_PATH:CSTAR_PROJECT"
  cstar() { win_cstar "${cache:-$CSTAR_WIN_RUN/cache}" "$CSTAR_WIN_RUN/tmp" "$@" </dev/null; }
else
  windows=""
  cstar() { XDG_CACHE_HOME="${cache:-${XDG_CACHE_HOME:-}}" "$CSTAR_BIN" "$@" </dev/null; }
fi

note() { detail+="  $*"$'\n'; }
# says WANT_STATUS TEXT ARGS...: the exit status and all that cstar prints.
says() {
  local want=$1 text=$2 got rc
  shift 2
  got="$(cstar "$@" 2>&1)"
  rc=$?
  [ "$rc" -eq "$want" ] && [ "$got" = "$text" ] ||
    note "($(basename "$PWD")) cstar $*: exit $rc, '$got'; expected exit $want, '$text'"
}
# fails TEXT ARGS...: exit 1, and TEXT in what it prints ('\' read as '/').
fails() {
  local text got rc
  text="$(printf %s "$1" | tr '\\' /)"
  shift
  got="$(cstar "$@" 2>&1)"
  rc=$?
  [ "$rc" -eq 1 ] && printf '%s\n' "$got" | tr '\\' '/' | grep -qF -- "$text" ||
    note "($(basename "$PWD")) cstar $*: exit $rc, '$got'; expected exit 1, '$text'"
}
package() { # package FOLDER NAME [DEPENDENCY...]: its cstar.toml
  mkdir -p "$1"
  printf '[package]\nname = "%s"\nversion = "1.0.0"\n[dependencies]\n' "$2" >"$1/cstar.toml"
  local folder=$1 d
  shift 2
  for d in "$@"; do printf '%s\n' "$d" >>"$folder/cstar.toml"; done
}
# app -> ports -> deep, side by side; `ports` has a module in a subfolder.
three_packages() {
  package app app 'ports = { path = "../ports" }'
  package ports ports 'deep = { path = "../deep" }'
  package deep deep
  mkdir -p app/src ports/net
  printf 'wrap(x):\n    return "<" + x + ">"\n' >deep/__init__.cst
  printf 'import deep\nimport tcp\nhi(name):\n    return deep.wrap(name) + tcp.mark()\n' >ports/__init__.cst
  printf 'mark():\n    return "!"\n' >ports/tcp.cst
  printf 'from tcp import mark\nimport deep\nq():\n    return deep.wrap("q") + mark()\n' >ports/net/query.cst
  printf 'import ports\nfrom ports.tcp import mark\nimport ports.net.query as n\nprint(ports.hi("a"), mark(), n.q())\n' >app/src/main.cst
}

. "$(dirname "$0")/git_checks.sh"
# Python is python3 or python, whichever really runs (Windows has an alias that
# only opens the Store).
python=""
for p in python3 python; do
  "$p" -c '' >/dev/null 2>&1 && python=$p && break
done
tools="$(cd "$(dirname "$0")" && pwd)"
[ -z "$windows" ] || [ "${CSTAR_MODE:-}" != native ] || tools="$(cygpath -m "$tools")"
c1=1111111111111111111111111111111111111111
c2=2222222222222222222222222222222222222222
c3=3333333333333333333333333333333333333333
# app -> scan (by version) and ports (by commit); ports -> deep (by version).
# They come from git: install.py puts them in the cache of this check.
installed_packages() {
  cache="$PWD/cache"
  mkdir -p cache app/src src/ports/net src/ports/docs
  package app app "ports = { git = \"https://h/ports.git\", rev = \"$c1\" }" \
    'scan = { git = "git@h:me/scan", version = "0.2.1" }'
  package src/ports ports 'deep = { git = "https://h/deep", version = "1.0.0" }'
  package src/deep deep
  package src/scan scan
  sed -i 's/1.0.0/1.4.0/' src/deep/cstar.toml
  sed -i 's/1.0.0/0.2.3/' src/scan/cstar.toml
  printf 'wrap(x):\n    return "<" + x + ">"\n' >src/deep/__init__.cst
  printf 'import deep\nimport tcp\nhi(name):\n    return deep.wrap(name) + tcp.mark()\n' >src/ports/__init__.cst
  printf 'mark():\n    return "!"\n' >src/ports/tcp.cst
  printf 'import tcp\nq():\n    return "q" + tcp.mark()\n' >src/ports/net/query.cst
  printf 'line\r\n\0\377' >src/ports/docs/data.bin
  : >"src/ports/docs/empty file"
  printf 'n():\n    return 7\n' >src/scan/__init__.cst
  printf 'import ports\nimport scan\nfrom ports.net.query import q\nprint(ports.hi("a"), q(), scan.n())\n' >app/src/main.cst
  install
}
install() {
  "$python" -B "$tools/install.py" cache app/cstar.lock \
    scan src/scan 0.2.3 git@h:me/scan.git $c3 ports src/ports 1.0.0 https://h/ports $c1 \
    deep src/deep 1.4.0 https://h/deep/ $c2 || note "install.py failed"
}
ports=cache/cstar/packages/ports/$c1

pkg_path() {
  three_packages
  local want='<a>! ! <q>!'
  mkdir elsewhere
  says 0 "$want" run app/src/main.cst # ./ports and ./deep are in the current folder
  (cd app && says 0 "$want" run src/main.cst; printf %s "$detail" >../d1)
  (cd app/src && says 0 "$want" run main.cst; printf %s "$detail" >../../d2)
  (cd ports && says 0 "$want" run ../app/src/main.cst; printf %s "$detail" >../d3)
  (cd elsewhere && says 0 "$want" run ../app/src/main.cst &&
    says 0 "" check ../app/src/main.cst
    says 0 "" build ../app/src/main.cst -o prog.exe
    [ "$(./prog.exe | tr -d '\r')" = "$want" ] || note "the built program printed something else"
    # A copy of the file, checked as if it were in the project.
    cp ../app/src/main.cst copy.cst
    fails "cannot find module 'ports'" check copy.cst
    CSTAR_PROJECT=../app/src says 0 "" check copy.cst
    printf %s "$detail" >../d4)
  detail+="$(cat d1 d2 d3 d4)"

  # An edited package is compiled again.
  printf 'mark():\n    return "?"\n' >ports/tcp.cst
  says 0 '<a>? ? <q>?' run app/src/main.cst

  # A package inside the project keeps its own dependencies. The manifest has a
  # byte-order mark and CRLF line ends, as Windows editors write them.
  mkdir -p in
  cp -r ports in/ports
  printf '[dependencies]\ndeep = { path = "../../deep" }\n[package]\nname = "ports"\nversion = "1.0.0"\n' >in/ports/cstar.toml
  printf '\xef\xbb\xbf# project\r\n[dependencies]\r\nports = { path = "ports" }\r\n' >in/cstar.toml
  printf 'import ports\nprint(ports.hi("in"))\n' >in/main.cst
  (cd in && says 0 '<in>?' run main.cst; printf %s "$detail" >../d5)
  detail+="$(cat d5)"

  if [ -z "$windows" ]; then
    export XDG_STATE_HOME="$PWD/state"
    says 0 "started 'main'" start app/src/main.cst
    local _
    for _ in $(seq 200); do
      cstar logs main >said 2>&1 || break # it did not start
      grep -qF '<a>? ? <q>?' said && break
      sleep 0.05
    done
    grep -qF '<a>? ? <q>?' said || note "start: $(cat said)"
    cstar delete main >said 2>&1 || note "delete: $(cat said)"
  fi
}

pkg_errors() {
  mkdir -p p/src ports other nover
  printf 'import ports\n' >p/src/main.cst
  package other another
  printf '[package]\nname = "ports"\n' >nover/cstar.toml
  # bad LINE:COLUMN MESSAGE CONTENTS (as a printf format)
  bad() {
    # shellcheck disable=SC2059
    printf "$3" >p/cstar.toml
    fails "/p/cstar.toml:$1: error: $2" check p/src/main.cst
  }
  local d='[dependencies]\nports = ' h40=0123456789012345678901234567890123456789
  bad 1:4 'the file is not valid UTF-8' '# a\xff\n'
  bad 1:1 "expected '[section]' or 'key = value'" '"name" = "x"\n'
  bad 1:9 "expected ']' after the section name" '[package\n'
  bad 2:6 "expected '=' after key 'name'" '[package]\nname "x"\n'
  bad 2:8 'expected text in quotes, true, false or { ... }' '[package]\nname = 12\n'
  bad 2:8 'expected text in quotes, true, false or { ... }' '[package]\nname = ["a"]\n'
  bad 2:11 'expected a key' "$d{ , }\n"
  bad 2:22 "expected ',' or '}'" "$d{ path = \"a\" git = \"b\" }\n"
  bad 2:18 'a table inside a table is not supported' "$d{ path = { } }\n"
  bad 2:8 'text is not closed on this line' '[package]\nname = "x\n'
  bad 2:8 'multi-line text is not supported' '[package]\nname = """x"""\n'
  bad 2:10 'invalid escape in text' '[package]\nname = "x\\q"\n'
  bad 2:10 'control characters are not allowed' '[package]\nname = "x\001"\n'
  bad 2:12 'expected the end of the line' '[package]\nname = "x" y\n'
  bad 2:1 "section '[package]' appears twice" '[package]\n[package]\n'
  bad 3:1 "key 'name' appears twice" '[package]\nname = "x"\nname = "x"\n'
  bad 1:1 "unknown section '[dependency]'" '[dependency]\n'
  bad 2:1 "unknown key 'nmae'" '[package]\nnmae = "x"\n'
  bad 2:30 "unknown key 'branch'" "$d{ git = \"file:///x\", branch = \"b\" }\n"
  bad 1:1 "key 'name' is outside a section" 'name = "x"\n'
  bad 2:8 "'name' must be text" '[package]\nname = true\n'
  bad 3:9 'this package needs cstar 99.0 or newer; this is cstar ' '[package]\nnew = "x"\ncstar = "99.0"\n[[new]]\n'
  bad 2:8 "invalid package name 'My-App'" '[package]\nname = "My-App"\n'
  bad 2:8 "invalid package name 'import'" '[package]\nname = "import"\n'
  bad 2:8 "invalid package name 'print'" '[package]\nname = "print"\n'
  bad 2:11 "invalid version '1.02.0'; write it as 1.2.0" '[package]\nversion = "1.02.0"\n'
  bad 2:9 "dependency 'ports' must be { path = \"...\" } or { git = \"...\", version = \"...\" }" "$d\"1.2.0\"\n"
  bad 2:9 "dependency 'ports' needs either 'path' or 'git'" "$d{ }\n"
  bad 2:9 "dependency 'ports' needs either 'version' or 'rev'" "$d{ git = \"file:///x\" }\n"
  bad 2:23 "'version' can't be used with 'path'" "$d{ path = \"a\", version = \"1.0.0\" }\n"
  bad 4:1 "a package can't depend on itself" '[package]\nname = "ports"\n'"$d{ path = \"a\" }\n"
  bad 2:18 "invalid path '../a\\b'; use '/' between folders" "$d{ path = '../a\\\\b' }\n"
  local u
  for u in '--upload-pack=touch x' 'ext::sh -c x' 'http://h/p' 'ssh://-oProxyCommand=x/p' \
    '-x@h:p' 'u@-h:p' 'https:///p' '../p' 'https://h/a b'; do
    bad 2:17 "invalid git URL '$u'" "$d{ git = \"$u\", version = \"1.0.0\" }\n"
  done
  bad 2:17 "a git URL can't contain a user name or password" "$d{ git = \"https://me:pw@h/p\", version = \"1.0.0\" }\n"
  bad 2:38 "invalid commit 'abc123'; write the full id" "$d{ git = \"https://h/p\", rev = \"abc123\" }\n"
  # Using a package.
  bad 2:1 "no package 'ports' in '../none': there is no cstar.toml" "$d{ path = \"../none\" }\n"
  bad 2:1 "no package 'ports' in '" "$d{ path = \"../ports\" }\n"
  fails "/ports': there is no cstar.toml" check p/src/main.cst
  bad 2:1 "the package in '" "$d{ path = \"../other\" }\n"
  fails "/other' is named 'another', not 'ports'" check p/src/main.cst
  bad 2:1 "the package in '" "$d{ path = \"../nover\" }\n"
  fails "/nover' has no 'version' in its cstar.toml" check p/src/main.cst
  for u in https://h/p/q.git ssh://git@h:22/p git@h:p/q file:///srv/p; do
    bad 2:1 "cstar.lock does not match cstar.toml; run 'cstar install'" "$d{ git = \"$u\", rev = \"$h40\" }\n"
  done
  # More than 1 MiB.
  { echo '[package]'; head -c 1048576 /dev/zero | tr '\0' '#'; } >p/cstar.toml
  fails '/p/cstar.toml:1:1: error: the file is larger than 1 MiB' check p/src/main.cst
  # A git dependency that is not imported does no harm; nor does a missing one.
  # shellcheck disable=SC2059
  printf "$d"'{ git = "https://h/p", version = "1.0.0" }\ngone = { path = "nowhere" }\n' >p/cstar.toml
  printf 'print("fine")\n' >p/src/local.cst
  printf 'import local\n' >p/src/main.cst
  says 0 fine run p/src/main.cst
}

pkg_isolation() {
  three_packages
  # The project does not see what only its package names.
  mkdir cwd
  printf 'import deep\n' >app/src/undeclared.cst
  (cd cwd && fails "cannot find module 'deep'" run ../app/src/undeclared.cst
    # A package sees neither the current folder nor $CSTAR_PATH ...
    printf 'mark():\n    return "stolen"\n' >helper.cst
    printf 'import helper\n' >../ports/needs.cst
    printf 'import ports.needs\n' >../app/src/needs.cst
    fails "/ports/needs.cst:1:1: error: cannot find module 'helper'" run ../app/src/needs.cst
    CSTAR_PATH=. fails "/ports/needs.cst:1:1: error: cannot find module 'helper'" run ../app/src/needs.cst
    # ... and its own files come first: this tcp.cst is not picked up.
    cp helper.cst tcp.cst
    says 0 '<a>! ! <q>!' run ../app/src/main.cst
    printf %s "$detail" >../d1)
  detail+="$(cat d1)"

  # The order for a file of the project: its folder, the current folder, the
  # project's folder, the packages, $CSTAR_PATH. Take them away one by one.
  mkdir order order/sub order/env order/here
  package order ordered 'who = { path = "sub" }'
  package order/sub who
  mkdir order/src
  printf 'import who\nprint(who.w())\n' >order/src/main.cst
  w() { printf 'w():\n    return "%s"\n' "$2" >"$1"; }
  w order/src/who.cst importer
  w order/here/who.cst current
  w order/who.cst project
  w order/sub/__init__.cst package
  w order/env/who.cst path
  (cd order/here
    export CSTAR_PATH=../env
    says 0 importer run ../src/main.cst; rm ../src/who.cst
    says 0 current run ../src/main.cst; rm who.cst
    says 0 project run ../src/main.cst; rm ../who.cst
    says 0 package run ../src/main.cst; rm ../sub/__init__.cst
    says 0 path run ../src/main.cst; rm ../env/who.cst
    fails "cannot find module 'who'" run ../src/main.cst
    printf %s "$detail" >../../d2)
  detail+="$(cat d2)"

  # A package's own tests import it by its name.
  mkdir ports/tests
  printf 'import ports\nimport ports.net.query\nprint(ports.hi("own"), query.q())\n' >ports/tests/t.cst
  says 0 '<own>! <q>!' run ports/tests/t.cst

  # One name, two places.
  package twin deep
  cp deep/__init__.cst twin/
  package app app 'ports = { path = "../ports" }' 'deep = { path = "../twin" }'
  printf 'import ports\nimport deep\n' >app/src/two.cst
  (cd cwd && fails "/app/cstar.toml:6:1: error: package 'deep' is used from two places: '" run ../app/src/two.cst
    printf %s "$detail" >../d3)
  detail+="$(cat d3)"
}

pkg_owner() {
  local own=(chown)
  [ "$(id -u)" -eq 0 ] || own=(sudo -n chown)
  mkdir -p top/mine
  : >top/cstar.toml
  : >top/mine/m.cst
  printf 'import m\nprint("ran")\n' >top/mine/main.cst
  if ! "${own[@]}" 65534 top/cstar.toml 2>/dev/null; then
    echo "needs root or sudo" >"$work/pkg_owner.skip"
    return
  fi
  fails "/top/cstar.toml': it belongs to another user" run top/mine/main.cst
  # The owner of the program may have a cstar.toml.
  "${own[@]}" 65534 top/mine/main.cst
  says 0 ran run top/mine/main.cst
  "${own[@]}" "$(id -u)" top/mine/main.cst top/cstar.toml
  says 0 ran run top/mine/main.cst
  # A link of another user to a file of ours.
  mv top/cstar.toml top/real.toml
  ln -s real.toml top/cstar.toml
  says 0 ran run top/mine/main.cst
  "${own[@]}" -h 65534 top/cstar.toml
  fails "/top/cstar.toml': it belongs to another user" run top/mine/main.cst

  # The lock file of a package from git.
  installed_packages
  says 0 '<a>! q! 7' run app/src/main.cst
  "${own[@]}" 65534 app/cstar.lock
  fails "/app/cstar.lock': it belongs to another user" run app/src/main.cst
}

pkg_lock() {
  installed_packages
  local want='<a>! q! 7'
  if [ -z "$windows" ]; then # nothing may start git
    mkdir bin
    printf '#!/bin/sh\ntouch "%s/git-ran"\n' "$PWD" >bin/git
    chmod +x bin/git
    export PATH="$PWD/bin:$PATH"
  fi
  says 0 "$want" run app/src/main.cst
  says 0 "" check app/src/main.cst
  says 0 "" build app/src/main.cst -o prog.exe
  [ "$(./prog.exe | tr -d '\r')" = "$want" ] || note "the built program printed something else"
  mkdir elsewhere
  (cd elsewhere && says 0 "$want" run ../app/src/main.cst; printf %s "$detail" >../d1)
  detail+="$(cat d1)"

  # What only `ports` names can't be imported.
  printf 'import deep\n' >app/src/undeclared.cst
  fails "cannot find module 'deep'" run app/src/undeclared.cst
  # A package in a local folder finds its package from git in the project's file.
  package local local "scan = { git = \"https://h/other\", version = \"0.2.0\" }"
  printf 'import scan\nn():\n    return scan.n() + 1\n' >local/__init__.cst
  package app2 app2 'local = { path = "../local" }'
  printf 'import local\nprint(local.n())\n' >app2/main.cst
  sed 's#git@h:me/scan.git#https://h/other#' app/cstar.lock >app2/cstar.lock
  says 0 8 run app2/main.cst

  # As git checks the file out on Windows.
  sed -i 's/$/\r/' app/cstar.lock
  says 0 "" check app/src/main.cst
  says 0 "$want" run app/src/main.cst

  # A cached program needs no comparison, but its key has the checksum.
  says 0 "$want" run app/src/main.cst
  echo more >>$ports/docs/data.bin
  says 0 "$want" run app/src/main.cst
  sed -i 's/^sha256 = "......../sha256 = "00000000/' app/cstar.lock
  fails "was changed after it was installed" run app/src/main.cst
  [ ! -e git-ran ] || note "git was started"

  if [ -z "$windows" ]; then
    install
    export XDG_STATE_HOME="$PWD/state"
    says 0 "started 'main'" start app/src/main.cst
    local _
    for _ in $(seq 200); do
      cstar logs main >said 2>&1 || break # it did not start
      grep -qF "$want" said && break
      sleep 0.05
    done
    grep -qF "$want" said || note "start: $(cat said)"
    echo more >>$ports/docs/data.bin
    fails "was changed after it was installed" restart main
    cstar delete main >said 2>&1 || note "delete: $(cat said)"
  fi
}

pkg_changed() {
  installed_packages
  local text="/app/cstar.toml:5:1: error: package 'ports' was changed after it was installed; run 'cstar install'"
  # changed WHAT: every command refuses it, and that is the only error.
  changed() {
    local got c
    for c in run check "build -o x.exe"; do
      # shellcheck disable=SC2086
      got="$(cstar ${c%% *} app/src/main.cst $([ "$c" = "${c#* }" ] || echo "${c#* }") 2>&1)"
      [ $? -eq 1 ] && [ "$(grep -c 'error:' <<<"$got")" = 1 ] &&
        printf '%s\n' "$got" | tr '\\' / | grep -qF -- "$text" || note "$1, $c: '$got'"
    done
    install
  }
  echo '// x' >>$ports/tcp.cst;            changed "an imported file"
  echo 'x = (' >>$ports/tcp.cst;           changed "an imported file that is no program now"
  rm $ports/net/query.cst;                 changed "an imported file is gone"
  echo x >>$ports/docs/data.bin;           changed "a file that nothing imports"
  rm "$ports/docs/empty file";             changed "an empty file is gone"
  : >$ports/new;                           changed "an added empty file"
  mkdir $ports/.h; : >$ports/.h/.x;        changed "an added hidden file"
  mv $ports/docs $ports/docs2;             changed "a renamed folder"
  rm $ports/cstar.toml;                    changed "no cstar.toml"
  echo '[' >>$ports/cstar.toml;            changed "a damaged cstar.toml"
  sed -i 's/$/\r/' $ports/tcp.cst;         changed "other line ends"
  rm -r $ports; mkdir $ports;              changed "an empty folder"
  if [ -z "$windows" ]; then
    mv $ports/tcp.cst t.cst; ln -s "$PWD/t.cst" $ports/tcp.cst; changed "a link to the same file"
    mv $ports/docs docs; ln -s "$PWD/docs" $ports/docs;         changed "a link to the same folder"
    mv $ports p; ln -s "$PWD/p" $ports;                         changed "a link to the package"
    mkfifo $ports/pipe;                    changed "a pipe"
    truncate -s 65M $ports/big;            changed "too large"
  elif [ "$CSTAR_MODE" = native ]; then
    mv $ports/docs docs
    MSYS_NO_PATHCONV=1 cmd.exe /c mklink /J "$(cygpath -w $ports/docs)" "$(cygpath -w docs)" >/dev/null || note "no junction"
    changed "a junction to the same folder"
  fi
  # After all that, the packages as installed are accepted.
  says 0 '<a>! q! 7' run app/src/main.cst

  # The package of a package.
  echo x >cache/cstar/packages/deep/$c2/x
  fails "/$c1/cstar.toml:5:1: error: package 'deep' was changed after it was installed" check app/src/main.cst
}

pkg_lock_errors() {
  installed_packages
  local at="/app/cstar.toml:5:1: error: " main=app/src/main.cst
  local no="cstar.lock does not match cstar.toml; run 'cstar install'"
  local broken="cstar.lock is damaged; restore it, or delete it and run 'cstar install'"
  cp app/cstar.lock good
  # with SED TEXT: the message for an edited cstar.lock.
  with() {
    sed "$1" good >app/cstar.lock
    cmp -s good app/cstar.lock && note "no edit: $1"
    fails "$2" check $main
  }
  with 's/^version = 1$/version = 2/' "${at}cstar.lock was written by a newer cstar"
  with 's/^version = 1$/version = 0/' "$at$broken"
  with '/^name = "deep"/s/"$/" /' "$at$broken"
  with 's/"deep"/"zeep"/' "$at$broken" # not sorted
  with '1d' "$at$broken"
  with '$d' "$at$broken"
  with '4i <<<<<<< HEAD' "$at$broken"
  with 's/^commit = "1/commit = "g/' "$at$broken"
  : >app/cstar.lock
  fails "$at$broken" check $main
  rm app/cstar.lock
  fails "$at$no" check $main
  mkdir app/cstar.lock
  fails "${at}cannot read '" check $main
  rmdir app/cstar.lock
  # An entry that does not suit what is asked for.
  with "s#https://h/ports#https://h/fork#" "$at$no"
  with "s/$c1/$c2/" "$at$no"
  with 's/"0.2.3"/"0.2.0"/' "/app/cstar.toml:6:1: error: $no"
  with 's/"0.2.3"/"0.3.0"/' "/app/cstar.toml:6:1: error: $no"
  with 's/"1.4.0"/"2.0.0"/' "/$c1/cstar.toml:5:1: error: $no"
  with 's/"0.2.3"/"0.2.4"/' "/app/cstar.toml:6:1: error: $no" # not the package's own version
  # One entry is gone: only an import that needs it fails.
  sed '/"scan"/,$d' good | sed '$d' | sed '$d' >app/cstar.lock
  fails "/app/cstar.toml:6:1: error: $no" check $main
  printf 'import ports\nprint(ports.hi("b"))\n' >app/src/one.cst
  says 0 '<b>!' run app/src/one.cst
  cp good app/cstar.lock

  rm -r cache/cstar/packages/scan
  fails "/app/cstar.toml:6:1: error: package 'scan' is not installed; run 'cstar install'" check $main
  install

  # One name, two places: two URLs, a folder and a URL.
  sed -i 's#https://h/deep#https://h/deep2#' src/ports/cstar.toml
  install
  printf 'deep = { git = "https://h/deep", version = "1.0.0" }\n' >>app/cstar.toml
  printf 'import deep\nimport ports\n' >app/src/two.cst
  fails "/$c1/cstar.toml:5:1: error: package 'deep' is used from two places: 'https://h/deep' and 'https://h/deep2'" check app/src/two.cst
  sed -i 's#^deep = .*#deep = { path = "../src/deep" }#' app/cstar.toml
  fails "/$c1/cstar.toml:5:1: error: package 'deep' is used from two places: '" check app/src/two.cst

  # A package from git with a package in a folder.
  printf 'x = { path = "../x" }\n' >>src/ports/cstar.toml
  install
  fails "/$c1/cstar.toml:6:1: error: a package from git can't have 'path' dependencies" check app/src/one.cst
}

for c in "$@"; do
  (
    detail=""
    mkdir -p "$work/$c" && cd "$work/$c" && "$c"
    printf %s "$detail" >"$work/$c.detail"
  ) &
done
wait
