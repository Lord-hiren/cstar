#!/usr/bin/env bash
# tools/dist/linux/make-packages.sh — the Linux packages, for `make dist-linux`.
#
# Usage: tools/dist/linux/make-packages.sh <cstar binary> <version> <out dir>
#
# Writes into <out dir>:
#   cstar-<version>-linux-x86_64.tar.gz
#       cstar-<version>-linux-x86_64/{bin/cstar, install.sh, README.txt, LICENSE.txt}
#   cstar_<debian version>_amd64.deb
#       /usr/bin/cstar and /usr/share/doc/cstar/copyright; it depends on clang
#       and the libcurl headers, because cstar compiles every program with
#       clang and every program links libcurl.
# The Debian version spells a pre-release with "~" (0.4.0~preview.1), which
# Debian sorts before the release itself. The binary is stripped; files are
# owned by root in both archives. The glibc the packages need is read from the
# binary (see build-portable.sh for a driver that runs on older systems).
set -euo pipefail

if [ $# -ne 3 ]; then
  echo "usage: make-packages.sh <cstar binary> <version> <out dir>" >&2
  exit 2
fi
cstar=$1 version=$2 out=$3
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
debv=${version//-/\~}
name="cstar-$version-linux-x86_64"
deb="cstar_${debv}_amd64.deb"

# The driver must report the package's version. The one exception is a version
# ending in -upgradetest: an "older" package for the install tests' upgrade
# checks (Makefile, VERSION override), which carries the current driver.
got=$("$cstar" --version)
if [ "$got" != "cstar $version" ] && [ "${version%-upgradetest}" = "$version" ]; then
  echo "make-packages: $cstar reports '$got', expected 'cstar $version'" >&2
  exit 1
fi
# The newest glibc symbol version the driver uses is the glibc it needs; it
# goes into the .deb's Depends and the README, so no package claims less.
glibc=$(objdump -T "$cstar" | grep -oE 'GLIBC_[0-9]+\.[0-9]+' | sed 's/^GLIBC_//' | sort -uV | tail -n 1)
if [ -z "$glibc" ]; then
  echo "make-packages: cannot read the glibc version $cstar needs (objdump)" >&2
  exit 1
fi
if objdump -T "$cstar" | grep -q 'GLIBCXX_'; then
  echo "make-packages: $cstar links libstdc++ dynamically; build it with make" >&2
  exit 1
fi

work=$(mktemp -d "${TMPDIR:-/tmp}/cstar-dist.XXXXXX")
trap 'rm -rf "$work"' EXIT
mkdir -p "$out"

# ---- the .tar.gz ------------------------------------------------------------
t="$work/$name"
mkdir -p "$t/bin"
install -m 755 -s "$cstar" "$t/bin/cstar"
install -m 755 "$here/install.sh" "$t/install.sh"
sed -e "s/@VERSION@/$version/g" -e "s/@GLIBC@/$glibc/g" "$here/README.txt" > "$t/README.txt"
install -m 644 "$repo/LICENSE" "$t/LICENSE.txt"
chmod 644 "$t/README.txt"
tar --owner=0 --group=0 --numeric-owner --sort=name -C "$work" -czf "$out/$name.tar.gz" "$name"

# ---- the .deb ---------------------------------------------------------------
p="$work/deb"
mkdir -p "$p/DEBIAN" "$p/usr/bin" "$p/usr/share/doc/cstar"
install -m 755 -s "$cstar" "$p/usr/bin/cstar"
{
  echo "Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/"
  echo "Upstream-Name: cstar"
  echo "Source: https://github.com/Lord-hiren/cstar"
  echo
  echo "Files: *"
  echo "Copyright: $(sed -n 's/^Copyright (c) //p' "$repo/LICENSE" | head -n 1)"
  echo "License: MIT"
  # The licence text after its title and copyright line, indented as the
  # format requires (an empty line becomes " .").
  sed -n '4,$p' "$repo/LICENSE" | sed -e 's/^$/./' -e 's/^/ /'
} > "$p/usr/share/doc/cstar/copyright"
chmod 644 "$p/usr/share/doc/cstar/copyright"
size_kb=$(du -sk "$p/usr" | cut -f1)
cat > "$p/DEBIAN/control" <<EOF
Package: cstar
Version: $debv
Architecture: amd64
Maintainer: cstar project <https://github.com/Lord-hiren/cstar/issues>
Installed-Size: $size_kb
Depends: libc6 (>= $glibc), clang, libcurl4-openssl-dev | libcurl-dev
Section: devel
Priority: optional
Homepage: https://github.com/Lord-hiren/cstar
Description: Python-like language compiled to native code through C
 cstar is a Python-like language for security tooling and everyday programs.
 The cstar command translates a .cst program into one C file, compiles it with
 clang and runs it (cstar run), or writes a native executable (cstar build).
 .
 This is cstar $version, a preview of version ${version%%-*}.
EOF
chmod 644 "$p/DEBIAN/control"
dpkg-deb --root-owner-group -Zxz --build "$p" "$out/$deb" > /dev/null

echo "make-packages: wrote $out/$name.tar.gz and $out/$deb (they need glibc $glibc or newer)"
