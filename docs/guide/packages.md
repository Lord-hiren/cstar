# Packages

A **package** is a folder of `.cst` files with a name and a version. Your
program names the packages it uses in a file `cstar.toml` and imports them by
name, wherever their folders are.

> **Status (0.7, in development).** Packages in local folders work. cstar also
> compiles packages from git once they are installed, but the command that
> installs them, `cstar install`, comes with the next step of 0.7. Until then a
> program that imports one stops with an error that names this command.

## Make a package and use it

```text
work/
  ports/              # the package
    cstar.toml
    __init__.cst
    tcp.cst
  myscan/             # your program
    cstar.toml
    main.cst
```

The package says who it is:

```text
# ports/cstar.toml
[package]
name = "ports"
version = "1.0.0"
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
# myscan/main.cst
import ports
from ports.tcp import is_low

print(ports.describe(443), is_low(443))
```

`cstar run myscan/main.cst` prints `443/tcp True`, from any folder. An edit in
the package takes effect at the next `run`. A program made by `build` contains
the package's code and needs neither folder.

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

## Packages from git and `cstar.lock`

The file `cstar.lock`, next to `cstar.toml`, records for each package from git
the exact commit and a checksum of its files. So everyone who has your project
compiles the same code.

- **Commit it** together with `cstar.toml`. If only one of them changed, cstar
  says `cstar.lock does not match cstar.toml`.
- **Don't edit it.** cstar accepts it only as it wrote it. After a merge
  conflict, it has to be written again.
- **Installed packages are not for editing either.** They are in cstar's cache
  (`~/.cache/cstar/packages/`, on Windows `%LOCALAPPDATA%\cstar\packages\`), and
  all your projects share them. Before cstar compiles, it compares every file
  with the checksum and stops if one was changed, added or removed.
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

All messages are in [SPEC §16.3](../../SPEC.md#163-errors-in-cstartoml-normative)
and [§16.6](../../SPEC.md#166-the-file-cstarlock-normative).

Next: [modules and imports](modules.md) and the [CLI reference](cli.md).
