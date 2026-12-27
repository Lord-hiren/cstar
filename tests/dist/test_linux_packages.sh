#!/usr/bin/env bash
# tests/dist/test_linux_packages.sh <dist dir> [<old dist dir>] — install-tests
# the Linux packages.
#
# It installs and removes packages with apt and points this checkout's
# build/cstar at the installed driver, so run it as root on a throwaway system
# (a fresh container or VM), from a cstar checkout with no build/ of its own.
# CI runs it in clean ubuntu:22.04, debian:12 and ubuntu:24.04 containers
# (.github/workflows/ci.yml, job linux-install).
#
# <dist dir> holds the files `make dist` writes; the .deb and the .tar.gz are
# used. <old dist dir> holds the same packages under a lower version (make
# dist-linux VERSION=... DIST=dist-old; CI passes it): they are installed
# first, so the new ones install as upgrades. Without it the two upgrade checks
# print SKIP, which counts as a failure when CI=true. Each check prints PASS <name> or FAIL <name> followed by indented
# detail lines; the last lines are summaries. Exit 0 when every check passed,
# 1 otherwise, 2 on wrong usage.
#
#   deb_install    apt-get install ./cstar_<version>_amd64.deb also installs
#                  clang and the libcurl headers (over the older .deb, if given)
#   deb_upgrade    the older .deb was installed first, and dpkg now lists the
#                  new version
#   deb_version    /usr/bin/cstar --version names the version in the file name
#   deb_suite      tests/run_tests.sh passes, cases and checks, with
#                  build/cstar pointing at /usr/bin/cstar
#   deb_purge      apt-get purge cstar leaves neither /usr/bin/cstar nor
#                  /usr/share/doc/cstar
#   tgz_install    install.sh --prefix <dir> installs <dir>/bin/cstar (over the
#                  older tarball's install, if given)
#   tgz_upgrade    the older tarball was installed there first, and <dir>/bin
#                  now holds only cstar, which runs
#   tgz_use        that cstar runs a program and builds one that runs
#   tgz_uninstall  install.sh --uninstall --prefix <dir> leaves nothing in <dir>/bin
set -u

if [ $# -lt 1 ] || [ $# -gt 2 ] || [ ! -d "$1" ] || { [ $# -eq 2 ] && [ ! -d "$2" ]; }; then
  echo "usage: test_linux_packages.sh <dist dir> [<old dist dir>]" >&2
  exit 2
fi
dist=$(cd "$1" && pwd)
old=""
[ $# -eq 2 ] && old=$(cd "$2" && pwd)
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
cd "$repo" || exit 2

if [ "$(id -u)" -ne 0 ]; then
  echo "test_linux_packages: run as root on a throwaway system (it installs packages)" >&2
  exit 2
fi
if [ -e build/cstar ] && [ ! -L build/cstar ]; then
  echo "test_linux_packages: build/cstar is a real build; use a checkout without build/" >&2
  exit 2
fi

shopt -s nullglob
debs=("$dist"/cstar_*_amd64.deb)
tgzs=("$dist"/cstar-*-linux-x86_64.tar.gz)
if [ "${#debs[@]}" -ne 1 ] || [ "${#tgzs[@]}" -ne 1 ]; then
  echo "test_linux_packages: $dist needs exactly one .deb and one .tar.gz" >&2
  exit 2
fi
deb=${debs[0]} tgz=${tgzs[0]}
version=$(basename "$tgz")
version=${version#cstar-}
version=${version%-linux-x86_64.tar.gz}
debversion=$(basename "$deb")
debversion=${debversion#cstar_}
debversion=${debversion%_amd64.deb}
old_deb="" old_tgz=""
if [ -n "$old" ]; then
  debs=("$old"/cstar_*_amd64.deb)
  tgzs=("$old"/cstar-*-linux-x86_64.tar.gz)
  if [ "${#debs[@]}" -ne 1 ] || [ "${#tgzs[@]}" -ne 1 ]; then
    echo "test_linux_packages: $old needs exactly one .deb and one .tar.gz" >&2
    exit 2
  fi
  old_deb=${debs[0]} old_tgz=${tgzs[0]}
  old_debversion=$(basename "$old_deb")
  old_debversion=${old_debversion#cstar_}
  old_debversion=${old_debversion%_amd64.deb}
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export XDG_CACHE_HOME="$work/cache"
export DEBIAN_FRONTEND=noninteractive

passed=0
failed=0
summary=()
# report <name> <details>: PASS when <details> is empty, else FAIL with them
report() {
  if [ -z "$2" ]; then
    passed=$((passed + 1))
    echo "PASS $1"
  else
    failed=$((failed + 1))
    echo "FAIL $1"
    printf '%s' "$2" | head -n 40 | sed 's/^/  /'
  fi
}

# skip <name> <reason>: SKIP, which CI=true counts as a failure
skip() {
  if [ "${CI:-}" = true ]; then
    report "$1" "skipped under CI=true: $2"$'\n'
  else
    echo "SKIP $1 ($2)"
  fi
}

# ---- the .deb ---------------------------------------------------------------
apt-get update -q > "$work/apt.log" 2>&1
old_deb_problem=""
if [ -n "$old_deb" ]; then
  if ! apt-get install -y -q "$old_deb" >> "$work/apt.log" 2>&1; then
    old_deb_problem="apt-get install of the older .deb failed:"$'\n'"$(tail -n 15 "$work/apt.log")"$'\n'
  else
    got=$(dpkg-query -W -f '${Version}' cstar 2>&1)
    [ "$got" = "$old_debversion" ] || old_deb_problem="after the older .deb dpkg lists '$got', expected '$old_debversion'"$'\n'
  fi
fi

d=""
if ! apt-get install -y -q "$deb" python3 procps git >> "$work/apt.log" 2>&1; then
  d+="apt-get install failed:"$'\n'"$(tail -n 15 "$work/apt.log")"$'\n'
else
  command -v clang > /dev/null || d+="clang was not installed with the package"$'\n'
  printf '#include <curl/curl.h>\n' | clang -E -x c - > /dev/null 2>&1 ||
    d+="curl/curl.h was not installed with the package"$'\n'
fi
report deb_install "$d"
installed=$([ -z "$d" ] && echo yes || echo no)

if [ -n "$old_deb" ]; then
  d=$old_deb_problem
  got=$(dpkg-query -W -f '${Version}' cstar 2>&1)
  [ "$got" = "$debversion" ] || d+="after the upgrade dpkg lists '$got', expected '$debversion'"$'\n'
  report deb_upgrade "$d"
else
  skip deb_upgrade "no older packages given"
fi

d=""
got=$(/usr/bin/cstar --version 2>&1) || true
[ "$got" = "cstar $version" ] || d+="/usr/bin/cstar --version printed '$got', expected 'cstar $version'"$'\n'
report deb_version "$d"

d=""
if [ "$installed" = yes ]; then
  made_build=no
  [ -d build ] || { mkdir build && made_build=yes; }
  ln -sfn /usr/bin/cstar build/cstar
  bash tests/run_tests.sh > "$work/suite.log" 2>&1
  rc=$?
  rm -f build/cstar
  [ "$made_build" = yes ] && rmdir build 2> /dev/null
  line=$(grep -E '^passed: [0-9]+ failed: [0-9]+$' "$work/suite.log" | tail -n 1)
  summary+=("suite: ${line:-no summary line} ($(clang --version | head -n 1))")
  if [ "$rc" -ne 0 ]; then
    d+="tests/run_tests.sh exited with $rc (${line:-no summary line}):"$'\n'
    d+="$(awk '/^FAIL/ { show = 1; print; next } /^ / && show { print; next } { show = 0 }' "$work/suite.log" | head -n 30)"$'\n'
  fi
else
  d+="skipped: the package is not installed"$'\n'
fi
report deb_suite "$d"

d=""
if apt-get purge -y -q cstar > "$work/purge.log" 2>&1; then
  [ -e /usr/bin/cstar ] && d+="/usr/bin/cstar is still there"$'\n'
  [ -e /usr/share/doc/cstar ] && d+="/usr/share/doc/cstar is still there"$'\n'
  dpkg -s cstar > /dev/null 2>&1 && d+="dpkg still lists cstar as installed"$'\n'
else
  d+="apt-get purge failed:"$'\n'"$(tail -n 10 "$work/purge.log")"$'\n'
fi
report deb_purge "$d"

# ---- the .tar.gz --------------------------------------------------------------
# clang and the libcurl headers stay installed after the purge, as the
# tarball's README asks for them.
prefix="$work/prefix"
top="$work/tgz/cstar-$version-linux-x86_64"
mkdir -p "$work/tgz"
old_tgz_problem=""
if [ -n "$old_tgz" ]; then
  mkdir -p "$work/oldtgz"
  if ! tar -xzf "$old_tgz" -C "$work/oldtgz"; then
    old_tgz_problem="tar could not unpack $(basename "$old_tgz")"$'\n'
  else
    old_top=("$work"/oldtgz/cstar-*-linux-x86_64)
    "${old_top[0]}/install.sh" --prefix "$prefix" > "$work/install-old.log" 2>&1 ||
      old_tgz_problem="the older install.sh --prefix failed:"$'\n'"$(cat "$work/install-old.log")"$'\n'
    [ -x "$prefix/bin/cstar" ] || old_tgz_problem+="the older tarball installed no $prefix/bin/cstar"$'\n'
  fi
fi
d=""
if ! tar -xzf "$tgz" -C "$work/tgz"; then
  d+="tar could not unpack $(basename "$tgz")"$'\n'
elif ! "$top/install.sh" --prefix "$prefix" > "$work/install.log" 2>&1; then
  d+="install.sh --prefix failed:"$'\n'"$(cat "$work/install.log")"$'\n'
else
  got=$("$prefix/bin/cstar" --version 2>&1) || true
  [ "$got" = "cstar $version" ] || d+="$prefix/bin/cstar --version printed '$got'"$'\n'
fi
report tgz_install "$d"

if [ -n "$old_tgz" ]; then
  d=$old_tgz_problem
  left=$(ls -A "$prefix/bin" 2> /dev/null | tr '\n' ' ')
  [ "$left" = "cstar " ] || d+="$prefix/bin holds: $left (expected only cstar)"$'\n'
  got=$("$prefix/bin/cstar" --version 2>&1) || true
  [ "$got" = "cstar $version" ] || d+="after the upgrade cstar --version printed '$got'"$'\n'
  report tgz_upgrade "$d"
else
  skip tgz_upgrade "no older packages given"
fi

d=""
printf 'print("hello from the tarball")\n' > "$work/hello.cst"
got=$("$prefix/bin/cstar" run "$work/hello.cst" 2>&1) || true
[ "$got" = "hello from the tarball" ] || d+="cstar run printed: $got"$'\n'
if (cd "$work" && "$prefix/bin/cstar" build hello.cst -o hello > "$work/build.log" 2>&1); then
  got=$("$work/hello" 2>&1) || true
  [ "$got" = "hello from the tarball" ] || d+="the built program printed: $got"$'\n'
else
  d+="cstar build failed: $(head -n 5 "$work/build.log")"$'\n'
fi
report tgz_use "$d"

d=""
if "$top/install.sh" --uninstall --prefix "$prefix" > "$work/uninstall.log" 2>&1; then
  left=$(ls -A "$prefix/bin" 2> /dev/null)
  [ -z "$left" ] || d+="left in $prefix/bin: $left"$'\n'
else
  d+="install.sh --uninstall failed:"$'\n'"$(cat "$work/uninstall.log")"$'\n'
fi
report tgz_uninstall "$d"

for s in "${summary[@]}"; do echo "$s"; done
echo "install: $passed passed, $failed failed ($(. /etc/os-release && echo "$PRETTY_NAME"))"
[ "$failed" -eq 0 ]
