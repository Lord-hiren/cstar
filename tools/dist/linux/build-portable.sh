#!/usr/bin/env bash
# tools/dist/linux/build-portable.sh — builds the cstar driver for the Linux
# packages on Ubuntu 22.04, so the packages also run on older systems.
#
# Usage (as root):  tools/dist/linux/build-portable.sh <chroot dir> <out binary>
# Then:             make dist LINUX_CSTAR=<out binary>
#
# Why: a driver needs the glibc of the system it was built on. `make` links
# libstdc++ and libgcc statically, but Ubuntu 24.04's copies call glibc
# 2.35-2.38 functions (_dl_find_object, arc4random, __isoc23_strtoul), so a
# driver built there needs glibc 2.38. Built on Ubuntu 22.04 (clang 14) it
# needs glibc 2.34 (Ubuntu 22.04, Debian 12, Fedora 35 or later).
#
# What it does:
#   - on first use, creates <chroot dir> with debootstrap (a minimal Ubuntu
#     22.04) and installs clang, make and the libcurl headers in it;
#   - copies this checkout's sources in (the working tree, not a commit) and
#     runs `make build/cstar` there;
#   - copies the result to <out binary>.
# Needs root (debootstrap, chroot, mount), and the network on first use.
# UBUNTU_MIRROR overrides http://archive.ubuntu.com/ubuntu.
set -euo pipefail

if [ $# -ne 2 ]; then
  echo "usage: build-portable.sh <chroot dir> <out binary>" >&2
  exit 2
fi
root=$1 out=$2
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../.." && pwd)
mirror=${UBUNTU_MIRROR:-http://archive.ubuntu.com/ubuntu}
if [ "$(id -u)" -ne 0 ]; then
  echo "build-portable: needs root (debootstrap, chroot, mount)" >&2
  exit 1
fi

if [ ! -x "$root/usr/bin/apt-get" ]; then
  debootstrap --variant=minbase jammy "$root" "$mirror"
fi

unmount_all() {
  for m in dev/pts dev proc; do
    if mountpoint -q "$root/$m"; then umount "$root/$m" || true; fi
  done
}
trap unmount_all EXIT
mountpoint -q "$root/proc" || mount -t proc proc "$root/proc"
mountpoint -q "$root/dev" || mount --bind /dev "$root/dev"
mountpoint -q "$root/dev/pts" || mount --bind /dev/pts "$root/dev/pts"
cp /etc/resolv.conf "$root/etc/resolv.conf"
cat > "$root/etc/apt/sources.list" <<EOF
deb $mirror jammy main universe
deb $mirror jammy-updates main universe
deb http://security.ubuntu.com/ubuntu jammy-security main universe
EOF

if ! chroot "$root" sh -c 'command -v clang++ && command -v make' > /dev/null 2>&1; then
  # Short timeouts with retries: a stalled mirror connection costs seconds, not minutes.
  apt_net=(-o Acquire::http::Timeout=20 -o Acquire::Retries=10)
  chroot "$root" env DEBIAN_FRONTEND=noninteractive apt-get "${apt_net[@]}" update -q
  chroot "$root" env DEBIAN_FRONTEND=noninteractive apt-get "${apt_net[@]}" install -y -q \
    clang make libcurl4-openssl-dev
fi

src="$root/root/cstar-src"
rm -rf "$src"
mkdir -p "$src/tools"
cp -r "$repo/Makefile" "$repo/LICENSE" "$repo/src" "$repo/runtime" "$src/"
cp "$repo/tools/embed.cpp" "$repo/tools/cpufp.cpp" "$src/tools/"
chroot "$root" env LC_ALL=C make -C /root/cstar-src build/cstar

mkdir -p "$(dirname "$out")"
cp "$src/build/cstar" "$out"
glibc=$(objdump -T "$out" | grep -oE 'GLIBC_[0-9]+\.[0-9]+' | sed 's/^GLIBC_//' | sort -uV | tail -n 1)
echo "build-portable: wrote $out ($("$out" --version); needs glibc $glibc)"
