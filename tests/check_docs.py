#!/usr/bin/env python3
"""tests/check_docs.py — verify the documentation against the real toolchain.

Three checks, all run by default:

  samples  Every ```python code block that is immediately followed by a
           ```text block (optionally with an "Output:" line between them) is
           written to `example.cst`, run with `build/cstar run`, and its
           combined output (stdout, then stderr) must equal the text block.
           Put `<!-- no-run -->` on the line before a ```python fence to skip
           a block (used for deliberately-failing "known issue" repros).

  commands The ```console blocks of a page are one terminal session, which starts
           in an empty /home/you. A line with "$ " is a command for bash, and the
           lines below it are what it prints. Every command must succeed. Output
           that the page shows must be exact; it may also show none. A step that
           the page tells in words, such as an edit, is a line
           `<!-- run: COMMAND -->`, which readers don't see. `<!-- no-run -->`
           skips a block here too. There is no network: https://github.com/you/NAME
           is an empty repository on this machine.

  links    Every relative Markdown link `[text](path#anchor)` must point at an
           existing file, and any `#anchor` must match a heading in it.

Usage:
  python3 tests/check_docs.py                 # all docs, all checks
  python3 tests/check_docs.py --samples       # only the code samples and commands
  python3 tests/check_docs.py --links         # only check links
  python3 tests/check_docs.py docs/guide/*.md # specific files

Needs build/cstar (run `make` first) and git. Each sample compiles with clang (about
15 s for the whole tree once the runtime object is cached); --links is instant. Exit code 0 = everything passed.
Not part of `make test`; run it whenever documentation or the language changes.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
from urllib.parse import unquote

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CSTAR = os.path.join(ROOT, "build", "cstar")

# A match can never cross a code fence: neither group may contain ```.
SAMPLE = re.compile(
    r"(<!-- no-run -->[ \t]*\n)?```python\n((?:(?!```).)*)```[ \t]*\n+"
    r"(?:Output[^\n]*\n+)?```text\n((?:(?!```).)*)```",
    re.S,
)
COMMANDS = re.compile(
    r"^(<!-- no-run -->[ \t]*\n)?```console\n(.*?)^```|^<!-- run: (.*?) -->[ \t]*$",
    re.S | re.M,
)
PAGE_SECONDS = 180  # for all commands of one page
LINK = re.compile(r"(?<!\!)\[[^\]]*\]\(([^)\s]+)\)")
FENCE = re.compile(r"^```")


def default_files():
    files = [os.path.join(ROOT, n)
             for n in ("README.md", "INSTALL.md", "SPEC.md", "CHANGELOG.md")]
    for base, _dirs, names in os.walk(os.path.join(ROOT, "docs")):
        files += [os.path.join(base, n) for n in sorted(names) if n.endswith(".md")]
    files.append(os.path.join(ROOT, "editors", "vscode", "README.md"))
    return [f for f in files if os.path.exists(f)]


def rel(path):
    return os.path.relpath(path, ROOT)


def check_samples(files):
    if not os.access(CSTAR, os.X_OK):
        print("error: build/cstar not found - run `make` first", file=sys.stderr)
        return 1
    work = tempfile.mkdtemp(prefix="cstar-docs-")
    try:
        return _run_samples(files, work) | _run_commands(files, work)
    finally:
        shutil.rmtree(work, ignore_errors=True)


def _run_samples(files, work):
    env = dict(os.environ, XDG_CACHE_HOME=os.path.join(work, "cache"))
    ok = failed = skipped = 0
    for md in files:
        text = open(md, encoding="utf-8").read()
        for m in SAMPLE.finditer(text):
            line = text[: m.start()].count("\n") + 1
            if m.group(1):
                skipped += 1
                continue
            src, want = m.group(2), m.group(3)
            with open(os.path.join(work, "example.cst"), "w", encoding="utf-8") as f:
                f.write(src)
            try:
                p = subprocess.run(
                    [CSTAR, "run", "example.cst"], cwd=work, env=env,
                    stdin=subprocess.DEVNULL, capture_output=True, text=True,
                    timeout=180,
                )
            except subprocess.TimeoutExpired:
                print(f"TIMEOUT  {rel(md)}:{line}")
                failed += 1
                continue
            got = p.stdout + p.stderr
            if got.rstrip("\n") == want.rstrip("\n"):
                ok += 1
            else:
                failed += 1
                print(f"MISMATCH {rel(md)}:{line}\n--- documented\n{want}--- actual\n{got}---")
    print(f"samples: {ok} passed, {failed} failed, {skipped} skipped (no-run)")
    return 1 if failed else 0


def page_commands(text):
    """(line, command, what the page shows or None) for each command of a page."""
    for m in COMMANDS.finditer(text):
        line = text[: m.start()].count("\n") + 1
        if m.group(3):
            yield line, m.group(3), None
        elif not m.group(1):
            for part in re.finditer(r"^\$ (.*)\n((?:(?!\$ ).*\n)*)", m.group(2), re.M):
                yield (line + 1 + m.group(2)[: part.start()].count("\n"),
                       part.group(1), part.group(2) or None)


def _run_commands(files, work):
    ok = failed = 0
    for md in files:
        text = open(md, encoding="utf-8").read()
        steps = list(page_commands(text))
        if not steps:
            continue
        page = tempfile.mkdtemp(dir=work)
        home = os.path.join(page, "home", "you")
        os.makedirs(home)
        # Without the GIT_* variables of a git hook, which name its repository.
        env = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}
        env.update(HOME=home, XDG_CACHE_HOME=os.path.join(work, "cache"),
                   PATH=os.path.dirname(CSTAR) + os.pathsep + env["PATH"],
                   GIT_CONFIG_GLOBAL=os.path.join(page, "gitconfig"),
                   GIT_CONFIG_NOSYSTEM="1", GIT_ALLOW_PROTOCOL="file")
        with open(env["GIT_CONFIG_GLOBAL"], "w", encoding="utf-8") as f:
            f.write("[user]\nname = you\nemail = you@example.com\n"
                    "[init]\ndefaultBranch = main\n"
                    f'[url "file://{page}/github/"]\ninsteadOf = https://github.com/\n'
                    f'[url "file://{home}/"]\ninsteadOf = file:///home/you/\n')
        for name in set(re.findall(r"https://github\.com/(you/[\w-]+)", text)):
            subprocess.run(["git", "init", "-q", "--bare", f"{page}/github/{name}"],
                           env=env, check=True)
        # One shell for the page; it stops at the first command that fails.
        script = "".join(f"{command}\nrc=$?; printf '\\036%s\\036' $rc; [ $rc = 0 ] || exit\n"
                         for _line, command, _want in steps)
        # `timeout` also ends the programs that the shell has started.
        p = subprocess.run(["timeout", "-k", "5", str(PAGE_SECONDS), "bash", "-c", script],
                           cwd=home, env=env, stdin=subprocess.DEVNULL,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        parts = p.stdout.split("\036") + [f"none, stopped after {PAGE_SECONDS} s"]
        for i, (line, command, want) in enumerate(steps):
            got, rc = parts[2 * i: 2 * i + 2]
            if rc == "0" and want in (None, got):
                ok += 1
                continue
            failed += 1  # the ones after it may only fail because of this one
            shown = "" if want is None else f"--- documented\n{want}"
            print(f"MISMATCH {rel(md)}:{line}: $ {command}\nexit code {rc}\n"
                  f"{shown}--- actual\n{got}---")
            break
    print(f"commands: {ok} passed, {failed} failed")
    return 1 if failed else 0


def slug(heading):
    h = heading.strip().lower().replace("`", "")
    h = re.sub(r"[^\w\- ]", "", h, flags=re.U)
    return h.replace(" ", "-")


def headings(path, cache={}):
    if path not in cache:
        slugs, in_fence = set(), False
        for ln in open(path, encoding="utf-8"):
            if FENCE.match(ln):
                in_fence = not in_fence
            elif not in_fence and ln.startswith("#"):
                slugs.add(slug(ln.lstrip("#")))
        cache[path] = slugs
    return cache[path]


def check_links(files):
    bad = n = 0
    for md in files:
        in_fence = False
        for no, ln in enumerate(open(md, encoding="utf-8"), 1):
            if FENCE.match(ln):
                in_fence = not in_fence
                continue
            if in_fence:
                continue
            for target in LINK.findall(re.sub(r"`[^`]*`", "", ln)):
                if re.match(r"^[a-z]+:", target):  # http:, mailto:, ...
                    continue
                n += 1
                path, _, anchor = target.partition("#")
                path = unquote(path)  # "Installing%20guide.md", as GitHub resolves it
                dest = os.path.normpath(os.path.join(os.path.dirname(md), path)) if path else md
                if not os.path.exists(dest):
                    print(f"BROKEN   {rel(md)}:{no}: {target} (no such file)")
                    bad += 1
                elif anchor and dest.endswith(".md") and anchor not in headings(dest):
                    print(f"BROKEN   {rel(md)}:{no}: {target} (no such heading)")
                    bad += 1
    print(f"links: {n} checked, {bad} broken")
    return 1 if bad else 0


def main(argv):
    args = [a for a in argv if not a.startswith("--")]
    flags = {a for a in argv if a.startswith("--")}
    files = [os.path.abspath(a) for a in args] or default_files()
    run_all = not (flags & {"--samples", "--links"})
    rc = 0
    if run_all or "--links" in flags:
        rc |= check_links(files)
    if run_all or "--samples" in flags:
        rc |= check_samples(files)
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
