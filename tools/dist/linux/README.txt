cstar for Linux (preview)
=========================

cstar @VERSION@ for x86-64 Linux with glibc @GLIBC@ or newer (see your
version with: ldd --version).

  bin/cstar       the cstar command
  install.sh      installs it (below)
  LICENSE.txt     cstar's licence (MIT)

cstar compiles every program with clang, and every program links libcurl, so
install these as well:

  Ubuntu, Debian:   sudo apt-get install clang libcurl4-openssl-dev
  Fedora:           sudo dnf install clang libcurl-devel
  Arch:             sudo pacman -S clang curl
  openSUSE:         sudo zypper install clang libcurl-devel

Installing
----------

  ./install.sh                             into ~/.local/bin (no sudo)
  sudo ./install.sh --prefix /usr/local     for every user
  ./install.sh --uninstall                 removes it (give the same --prefix)

You can also run bin/cstar from this folder without installing it.

Using it
--------

  cstar run hello.cst      compile (cached) and run
  cstar build hello.cst    write the executable ./hello
  cstar check hello.cst    check the program without compiling
  cstar --help             all commands

The first program you run may compile cstar's runtime for your CPU, which takes
a second or two. After that, a new program takes a fraction of a second, and
one you ran before starts at once. Compiled programs are cached in
~/.cache/cstar.

Documentation and source: https://github.com/Lord-hiren/cstar
