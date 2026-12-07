#!/bin/sh
# install.sh — installs cstar from this folder (the Linux .tar.gz).
#
#   ./install.sh                             into ~/.local/bin (no sudo needed)
#   sudo ./install.sh --prefix /usr/local     for every user
#   ./install.sh --uninstall [--prefix DIR]   removes it again
#
# It copies bin/cstar to <prefix>/bin/cstar, or removes that one file; nothing
# else is written. It never asks questions, so it also works in scripts.
set -eu

usage() {
  echo "usage: ./install.sh [--prefix DIR] [--uninstall]" >&2
  exit "${1:-2}"
}

here=$(cd "$(dirname "$0")" && pwd)
prefix="${HOME:?HOME is not set}/.local"
action=install
while [ $# -gt 0 ]; do
  case "$1" in
    --prefix) [ $# -ge 2 ] || usage; prefix=$2; shift 2 ;;
    --prefix=*) prefix=${1#--prefix=}; shift ;;
    --uninstall) action=uninstall; shift ;;
    -h|--help) usage 0 ;;
    *) echo "install.sh: unknown option '$1'" >&2; usage ;;
  esac
done
target="$prefix/bin/cstar"

if [ "$action" = uninstall ]; then
  if [ ! -e "$target" ]; then
    echo "Nothing to remove: $target does not exist."
    exit 0
  fi
  case "$("$target" --version 2>/dev/null || true)" in
    "cstar "*) ;;
    *) echo "install.sh: $target is not cstar; leaving it alone" >&2; exit 1 ;;
  esac
  rm -f "$target"
  echo "Removed $target."
  echo "The compiled-program cache can be deleted too: rm -rf \"\${XDG_CACHE_HOME:-\$HOME/.cache}/cstar\""
  exit 0
fi

# The build needs x86-64 and a recent enough glibc; find out before copying.
if ! version=$("$here/bin/cstar" --version 2>/dev/null); then
  echo "install.sh: bin/cstar does not run on this system." >&2
  echo "It needs x86-64 Linux and the glibc version named in README.txt (see yours with: ldd --version)." >&2
  exit 1
fi

mkdir -p "$prefix/bin"
# Copy, then rename, so a cstar that is running is never overwritten in place.
cp "$here/bin/cstar" "$target.new.$$"
chmod 755 "$target.new.$$"
mv -f "$target.new.$$" "$target"
echo "Installed $version as $target."

# cstar compiles every program with clang, and every program links libcurl.
missing=
command -v clang >/dev/null 2>&1 || missing="clang"
if [ -z "$missing" ] &&
   ! printf '#include <curl/curl.h>\n' | clang -E -x c - >/dev/null 2>&1; then
  missing="the libcurl headers"
fi
if [ -n "$missing" ]; then
  echo
  echo "cstar also needs clang and the libcurl headers; $missing is missing. Install them with:"
  if command -v apt-get >/dev/null 2>&1; then
    echo "  sudo apt-get install clang libcurl4-openssl-dev"
  elif command -v dnf >/dev/null 2>&1; then
    echo "  sudo dnf install clang libcurl-devel"
  elif command -v pacman >/dev/null 2>&1; then
    echo "  sudo pacman -S clang curl"
  elif command -v zypper >/dev/null 2>&1; then
    echo "  sudo zypper install clang libcurl-devel"
  else
    echo "  your package manager: clang, and the package that provides curl/curl.h"
  fi
fi

case ":${PATH:-}:" in
  *":$prefix/bin:"*) echo "Run: cstar --version" ;;
  *)
    echo
    echo "$prefix/bin is not on your PATH. Add it, then open a new terminal:"
    echo "  echo 'export PATH=\"$prefix/bin:\$PATH\"' >> ~/.profile"
    ;;
esac
