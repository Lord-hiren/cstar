# Packages

A **package** is a folder of `.cst` files with a name and a version. Your
program names the packages it uses in a file `cstar.toml` and imports them by
name, wherever their folders are.

> **Status.** Packages are new in 0.7, which is still in development.

## Make a package and use it

```console
$ cstar new --package ports
$ cstar new myscan
```

This makes a package and a program, each with its first files. Here they are with
one more file, `tcp.cst`:

```text
work/
  ports/              # the package
    cstar.toml
    __init__.cst
    tcp.cst
    tests/            # its test: change it together with the package
      test_ports.cst
  myscan/             # your program
    cstar.toml
    index.cst
```

The package says who it is:

```text
# ports/cstar.toml
[package]
name = "ports"
version = "0.1.0"
```

`__init__.cst` is what `import ports` gives you, and every other file is a
module of the package:

<!-- no-run -->
```python
# ports/__init__.cst
import tcp

describe(port):
    return str(port) + "/" + tcp.NAME
```

<!-- no-run -->
```python
# ports/tcp.cst
NAME = "tcp"

is_low(port):
    return port < 1024
```

The program says where the package is, and imports it:

```text
# myscan/cstar.toml
[dependencies]
ports = { path = "../ports" }
```

<!-- no-run -->
```python
# myscan/index.cst
import ports
from ports.tcp import is_low

print(ports.describe(443), is_low(443))
```

`cstar run myscan/index.cst` prints `443/tcp True`, from any folder. An edit in
the package takes effect at the next `run`. A program made by `build` contains
the package's code and needs neither folder.

To share the package with others, [publish it](publishing.md): that takes a git
repository and a tag.

## `cstar.toml`

cstar uses the nearest `cstar.toml` in the folder of your program or above it.
It looks for one only when the program imports something, and without one
imports work as described in [modules](modules.md).

| Key | Meaning |
|---|---|
| `[package]` `name` | the word to write after `import`: small letters, digits and `_`, starting with a letter |
| `[package]` `version` | `MAJOR.MINOR.PATCH` |
| `[package]` `cstar` | the oldest cstar that works, such as `"0.7"`; an older one stops with that message |
| `[package]` `description`, `license` | any text |
| `[dependencies]` `<name> = { path = "<folder>" }` | a package in a folder. A relative path counts from this `cstar.toml`, and `/` separates folders on Windows too |
| `[dependencies]` `<name> = { git = "<url>", version = "1.2.0" }` | a package from git: version 1.2.0 or a later compatible one |
| `[dependencies]` `<name> = { git = "<url>", rev = "<commit>" }` | a package from git: exactly this commit, with its full id |

A program needs `[package]` only if others use it as a package. The name in
`[dependencies]` must be the package's own `name`.

The file is a small part of TOML: text in quotes, `true`, `false` and
`{ … }` on one line. An unknown key or section is an error with its line, so a
typing mistake does not go unnoticed. Other programs can keep their settings
in sections named `[tool.<something>]`.

## What an import finds

In a file of your program, `import ports` looks in this order:

1. the folder of the importing file;
2. the current folder;
3. the folder of `cstar.toml`;
4. the packages in `[dependencies]`, and the project's own `name`;
5. the folders in `$CSTAR_PATH`.

So a file of your own wins over a package of the same name. In a file of a
**package** only its own folder and its own `[dependencies]` count. A package
never picks up a file from the folder you happen to be in.

- **Name what you import.** If `ports` uses a package `deep`, your program can't
  import `deep` until its own `cstar.toml` names it.
- **Test a package by its name.** A file in `ports/tests/` can `import ports`.
- **One package per name.** If two packages name different folders for the same
  package, that is an error.

## Packages from git

Run this in the folder of your project, with the URL of the package:

```text
$ cstar add https://github.com/someone/report
installed report 1.2.0
added report 1.2.0
```

Now `import report` works. cstar took the newest version and wrote this into
`cstar.toml` (it makes the file if there is none):

```text
[dependencies]
report = { git = "https://github.com/someone/report", version = "1.2.0" }
```

You can also write that line yourself and run `cstar install`.

| Command | Effect |
|---|---|
| `cstar add <url> 1.1.0` | takes that version |
| `cstar add <url> <commit>` | takes that commit (its full id), for a package without versions |
| `cstar add report` | updates to the newest version, which can be a new major one |
| `cstar add report 1.1.0` | goes to that version, up or down |
| `cstar install` | installs what `cstar.toml` and `cstar.lock` name |

**If the newest version is broken,** name the one before it:
`cstar add <url> 1.1.0`. Projects that have an older version keep it until you run
`add` there.

To remove a package, delete its line and run `cstar install`. `add` never puts a
package from another URL in the place of one that you use: delete the line first.

`add` and `install` need `git`; `cstar run` and `cstar build` never download
anything. Private repositories work with the keys
and passwords that `git clone` uses.

**Which version you get.** `version = "1.2.0"` asks for 1.2.0 or a later
compatible version: `1.x.y`, or for `0.2.0` only `0.2.x`. cstar takes the
*lowest* version that satisfies you and all packages that you use. A newer
release changes nothing until some `cstar.toml` asks for it. `cstar add` writes
such a wish.

**Nothing in a package is run** when it is installed. There are no install scripts,
and cstar refuses packages with links, submodules or file names that could
write somewhere else. Your program does run the package's code, so use only
packages that you trust.

## The file `cstar.lock`

The file `cstar.lock`, next to `cstar.toml`, records for each package from git
the exact commit and a checksum of its files. So everyone who has your project
compiles the same code.

- **Commit it** together with `cstar.toml`. If only one of them changed, cstar
  says `cstar.lock does not match cstar.toml`.
- **Got a project with a `cstar.lock`?** Run `cstar install` once. You get exactly
  the listed commits, even if the author moved a version tag since.
- **Don't edit it.** cstar accepts it only as it wrote it. After a merge
  conflict, take one side's file, or delete it, and run `cstar install`.
- **Installed packages are not for editing either.** They are in cstar's cache
  (`~/.cache/cstar/packages/`, on Windows `%LOCALAPPDATA%\cstar\packages\`), and
  all your projects share them. Before cstar compiles, it compares every file
  with the checksum and stops if one was changed, added or removed.
  `cstar install` repairs the package.
- To work on a package, get its repository and use it with `path`.

## If something is wrong

Mistakes are reported with the file and line:

```text
myscan/cstar.toml:2:1: error: no package 'ports' in 'work/port': there is no cstar.toml
  ports = { path = "../port" }
  ^
```

`cannot use '…/cstar.toml': it belongs to another user` (Linux) means that
someone else put a `cstar.toml` above your program, for example in `/tmp`. Move
your program, or give it a `cstar.toml` of its own.

All messages are in SPEC [§16.3](../../SPEC.md#163-errors-in-cstartoml-normative),
[§16.6](../../SPEC.md#166-the-file-cstarlock-normative),
[§16.9](../../SPEC.md#169-cstar-install-normative),
[§16.10](../../SPEC.md#1610-cstar-add-normative) and
[§16.11](../../SPEC.md#1611-cstar-new-normative).

Next: [publishing a package](publishing.md), [modules and imports](modules.md) and
the [CLI reference](cli.md).
