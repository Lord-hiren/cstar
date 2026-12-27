#!/usr/bin/env python3
"""Repositories that `cstar install` must refuse, and one that it must take.

    python3 hostile.py FOLDER

Makes one bare repository per case in FOLDER, tagged v1.0.0, and FOLDER/cases:
a line `<repository>\\t<text of the error>` each. The objects are written by hand,
because git itself refuses to make most of them. FOLDER/good is the case without
an error, and its files are in FOLDER/good.files.
"""
import hashlib
import os
import subprocess
import sys
import zlib

FILE, EXE, LINK, DIR, SUB = b"100644", b"100755", b"120000", b"40000", b"160000"


def write(repo, kind, data):
    raw = kind + b" " + str(len(data)).encode() + b"\0" + data
    name = hashlib.sha1(raw).hexdigest()
    folder = os.path.join(repo, "objects", name[:2])
    os.makedirs(folder, exist_ok=True)
    with open(os.path.join(folder, name[2:]), "wb") as f:
        f.write(zlib.compress(raw, 1))
    return bytes.fromhex(name)


def tree(repo, entries):
    """entries: (mode, name, contents); a list as contents is a folder, 20 bytes
    with mode DIR or SUB are an id."""
    out = b""
    for mode, name, what in sorted(entries, key=lambda e: e[1] + b"/" * (e[0] == DIR)):
        if isinstance(what, list):
            what = tree(repo, what)
        elif mode not in (DIR, SUB):
            what = write(repo, b"blob", what)
        out += mode + b" " + name + b"\0" + what
    return write(repo, b"tree", out)


def make(folder, name, entries):
    repo = os.path.join(folder, name)
    subprocess.run(["git", "init", "-q", "--bare", repo], check=True)
    toml = b'[package]\nname = "bad"\nversion = "1.0.0"\n'
    top = tree(repo, [(FILE, b"cstar.toml", toml), (FILE, b"__init__.cst", b"n():\n    return 1\n")] + entries)
    who = b"t <t@t> 1700000000 +0000\n"
    commit = write(repo, b"commit", b"tree " + top.hex().encode() + b"\nauthor " + who + b"committer " + who + b"\nx\n")
    os.makedirs(os.path.join(repo, "refs", "tags"), exist_ok=True)
    with open(os.path.join(repo, "refs", "tags", "v1.0.0"), "w", newline="\n") as f:
        f.write(commit.hex() + "\n")
    return repo


def main():
    folder = sys.argv[1]
    cases = []

    def bad(name, message, entries):
        make(folder, name, entries)
        cases.append(f"{name}\tpackage 'bad' {message}\n")

    x = b"x"
    bad("link", "contains a link: 'l'", [(LINK, b"l", b"/etc/passwd")])
    bad("linkdir", "contains a link: 'd/l'", [(DIR, b"d", [(LINK, b"l", b"..")])])
    bad("submodule", "contains a submodule: 's'", [(SUB, b"s", b"\1" * 20)])
    names = [
        ("up", [(DIR, b"..", [(FILE, b"escaped", x)])], "../escaped"),
        ("up2", [(FILE, b"../escaped", x)], "../escaped"),
        ("up3", [(DIR, b"a", [(DIR, b"..", [(DIR, b"..", [(FILE, b"escaped", x)])])])], "a/../../escaped"),
        ("absolute", [(FILE, b"/tmp/cstar-escaped", x)], "/tmp/cstar-escaped"),
        ("dot", [(DIR, b".", [(FILE, b"a", x)])], "./a"),
        ("dotgit", [(DIR, b".GIT", [(FILE, b"config", x)])], ".GIT/config"),
        ("backslash", [(FILE, b"..\\escaped", x)], "..\\escaped"),
        ("drive", [(FILE, b"c:escaped", x)], "c:escaped"),
        ("stream", [(FILE, b"a.cst:s", x)], "a.cst:s"),
        ("control", [(FILE, b"a\x1b[31m\n", x)], "a?[31m?"),
        ("device", [(FILE, b"Con.txt", x)], "Con.txt"),
        ("device2", [(DIR, b"lpt1", [(FILE, b"a", x)])], "lpt1/a"),
        ("dotend", [(FILE, b"a.", x)], "a."),
        ("spaceend", [(FILE, b"a ", x)], "a "),
        ("star", [(FILE, b"a*", x)], "a*"),
        ("latin1", [(FILE, b"\xe4", x)], None),
        ("case", [(FILE, b"Read", x), (FILE, b"read", x)], "read"),
        ("casedir", [(DIR, b"Net", [(FILE, b"a", x)]), (DIR, b"net", [(FILE, b"b", x)])], "net/b"),
        ("twice", [(FILE, b"a", x), (FILE, b"a", b"y")], "a"),
        ("filedir", [(FILE, b"a", x), (DIR, b"a", [(FILE, b"b", x)])], "a/b"),
    ]
    for name, entries, shown in names:
        end = f"'{shown}'" if shown else "'"
        bad(name, "has a file name that does not work on every system: " + end, entries)
    bad("many", "is too large", [(DIR, b"d", [(FILE, b"%d" % i, x) for i in range(10000)])])
    bad("large", "is too large", [(FILE, b"a", bytes(40 << 20)), (FILE, b"b", bytes(25 << 20))])

    # Ten folders with the same ten folders ...: a few objects, 10^12 files.
    repo = os.path.join(folder, "deep")
    make(folder, "deep", [])
    below = tree(repo, [(FILE, b"%d" % i, x) for i in range(10)])
    for _ in range(11):
        below = tree(repo, [(DIR, b"%d" % i, below) for i in range(10)])
    bad("deep", "is too large", [(DIR, b"d", below)])

    good = [
        (FILE, b".gitattributes", b"* text eol=crlf\n*.cst export-subst filter=evil\n"),
        (FILE, b"a.cst", b"// $Format:%H$\nN = 1\n"),
        (EXE, b"run.sh", b"#!/bin/sh\r\n\0"),
        (FILE, "ä b.txt".encode(), b""),
        (DIR, b"console", [(FILE, b"com10", bytes(range(256)) * 300), (FILE, b"...a", x)]),
    ]
    make(folder, "good", good)

    def put(base, entries):
        os.makedirs(base)
        for mode, name, what in entries:
            path = os.path.join(base, name.decode())
            if mode == DIR:
                put(path, what)
            else:
                with open(path, "wb") as f:
                    f.write(what)

    put(os.path.join(folder, "good.files"), good + [
        (FILE, b"cstar.toml", b'[package]\nname = "bad"\nversion = "1.0.0"\n'),
        (FILE, b"__init__.cst", b"n():\n    return 1\n")])
    with open(os.path.join(folder, "cases"), "w", encoding="utf-8", newline="\n") as f:
        f.writelines(cases)


if __name__ == "__main__":
    main()
