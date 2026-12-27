#!/usr/bin/env python3
"""Puts packages in place as `cstar install` will (SPEC §16.6, §16.7).

    python3 install.py CACHE LOCKFILE [NAME FOLDER VERSION GIT COMMIT]...

Copies each FOLDER to CACHE/cstar/packages/NAME/COMMIT and writes LOCKFILE. It
shares no code with cstar, so it also checks the two formats: the checksum and
the text of cstar.lock are written here from the SPEC alone.
"""
import hashlib
import os
import shutil
import sys


def checksum(folder):
    files = []
    for base, _, names in os.walk(os.fsencode(folder)):
        for name in names:
            path = os.path.join(base, name)
            rel = os.path.relpath(path, os.fsencode(folder))
            files.append((rel.replace(os.fsencode(os.sep), b"/"), path))
    sha = hashlib.sha256()
    for rel, path in sorted(files):
        with open(path, "rb") as f:
            data = f.read()
        sha.update(rel + b"\0" + str(len(data)).encode() + b"\0" + data)
    return sha.hexdigest()


def lock_text(entries):
    """entries: (name, version, git, commit, sha256)"""
    out = "# Written by cstar. Commit this file; do not edit it.\nversion = 1\n"
    for entry in sorted(entries):
        out += "\n[[package]]\n"
        for key, value in zip(("name", "version", "git", "commit", "sha256"), entry):
            value = value.replace("\\", "\\\\").replace('"', '\\"')
            out += f'{key} = "{value}"\n'
    return out


def main():
    cache, lock, rest = sys.argv[1], sys.argv[2], sys.argv[3:]
    entries = []
    for i in range(0, len(rest), 5):
        name, folder, version, git, commit = rest[i : i + 5]
        place = os.path.join(cache, "cstar", "packages", name, commit)
        if os.path.islink(place):
            os.unlink(place)
        shutil.rmtree(place, ignore_errors=True)
        shutil.copytree(folder, place)
        entries.append((name, version, git, commit, checksum(place)))
    with open(lock, "w", encoding="utf-8", newline="\n") as f:
        f.write(lock_text(entries))


if __name__ == "__main__":
    main()
