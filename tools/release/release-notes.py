#!/usr/bin/env python3
"""Print the GitHub Release notes for one cstar version.

usage: release-notes.py <version> [CHANGELOG.md]

The notes are the body of CHANGELOG.md's "## [<version>] ..." section (the
heading itself left out), with links relative to the repository made absolute
(pointing at the tag v<version>, as the release page is not in the
repository; a bare #anchor points into CHANGELOG.md), followed by a short
"Install" footer. Exits 1 when the section is missing or empty. CI's release
job runs it (.github/workflows/ci.yml); it uses only the standard library.
"""

import os
import re
import sys

REPO = "https://github.com/Lord-hiren/cstar"


def section(text, version):
    """The lines between "## [<version>]" and the next "## " heading."""
    lines = text.splitlines()
    head = re.compile(r"^## \[" + re.escape(version) + r"\](\s|$)")
    start = next((i for i, line in enumerate(lines) if head.match(line)), None)
    if start is None:
        return None
    end = next((i for i in range(start + 1, len(lines)) if lines[i].startswith("## ")), len(lines))
    return "\n".join(lines[start + 1:end]).strip("\n")


def absolute_links(body, version):
    """](path) -> ](https://github.com/.../blob/v<version>/path); #anchor -> CHANGELOG.md#anchor; URLs stay."""
    def fix(m):
        target = m.group(1)
        if re.match(r"^[a-z][a-z0-9+.-]*:", target):
            return m.group(0)
        if target.startswith("#"):  # an anchor in CHANGELOG.md itself
            target = "CHANGELOG.md" + target
        return "](" + REPO + "/blob/v" + version + "/" + target.lstrip("./") + ")"
    return re.sub(r"\]\(([^)\s]+)\)", fix, body)


def main(argv):
    if len(argv) not in (2, 3):
        print("usage: release-notes.py <version> [CHANGELOG.md]", file=sys.stderr)
        return 2
    version = argv[1]
    path = argv[2] if len(argv) == 3 else os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "..", "..", "CHANGELOG.md")
    with open(path, encoding="utf-8") as f:
        body = section(f.read(), version)
    if body is None:
        print(f"release-notes: CHANGELOG.md has no '## [{version}]' section", file=sys.stderr)
        return 1
    if not body.strip():
        print(f"release-notes: the '## [{version}]' section of CHANGELOG.md is empty", file=sys.stderr)
        return 1
    tag = "v" + version
    print(absolute_links(body, version))
    print()
    print("---")
    print()
    print("### Install")
    print()
    print(f"- **Windows:** `cstar-{version}-windows-x64-setup.exe` (per user, no admin rights) "
          f"or the portable `cstar-{version}-windows-x64.zip`.")
    print(f"- **Linux (x86-64, glibc 2.34+):** `cstar_{version.replace('-', '~')}_amd64.deb` "
          f"or `cstar-{version}-linux-x86_64.tar.gz`.")
    print(f"- Check downloads against `SHA256SUMS`. Step by step: "
          f"[INSTALL.md]({REPO}/blob/{tag}/INSTALL.md).")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
