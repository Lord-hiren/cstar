# Publishing a package

A [package](packages.md) is published when its files are in a git repository that
others can reach, and a tag such as `v0.1.0` marks the version. There is no
registry to sign up for. This page uses GitHub; any other git server works the
same way.

> **Status.** Packages are new in 0.7, which is still in development.

## Make the package

```console
$ cstar new --package ports
made ports/cstar.toml
made ports/__init__.cst
made ports/tests/test_ports.cst
test it with: cstar run ports/tests/test_ports.cst
$ cd ports
$ cstar run tests/test_ports.cst
ok
```

`ports` is the word that users write after `import`, and `__init__.cst` is what
that gives them: put your own functions there. Every other `.cst` file is a
module of the package, so `tcp.cst` is `ports.tcp`.

A test is a program that raises an error when a result is wrong. The one in
`tests/` shows how.

## Put it into a git repository

```console
$ git init -b main
$ git add .
$ git commit -m "First version"
```

Users get every file that you commit, so leave out what they don't need.
`cstar.toml` must be in the top folder of the repository.

Is there a repository already, for example one made on GitHub with a README and a
license? Then clone it, run `cstar new --package ports .` inside, and leave out
`git init` here and `git remote` below. The files that are there stay as they are.

## Publish the first version

A version is a tag: `v`, followed by the `version` in `cstar.toml`.

```console
$ git tag v0.1.0
```

**Try it before others do.** Add the package to another project, with the path of
its folder as the URL:

```console
$ cd ..
$ cstar new try
$ cd try
$ cstar add file:///home/you/ports
installed ports 0.1.0
added ports 0.1.0
$ cp ../ports/tests/test_ports.cst .
$ cstar run test_ports.cst
ok
```

On Windows, the URL of `C:\work\ports` is `file:///C:/work/ports`. The trial uses
what you committed, just as your users will, so it finds
[most mistakes](#when-the-trial-finds-a-mistake).

Now make an empty repository on GitHub, without a README or license, and push the
branch and the tag:

```console
$ cd ../ports
$ git remote add origin https://github.com/you/ports
$ git push origin main v0.1.0
```

That was all. Anybody can use the package in a project now:

<!-- run: cd .. && cstar new other && cd other && mine=$XDG_CACHE_HOME && XDG_CACHE_HOME=$PWD/cache -->
```console
$ cstar add https://github.com/you/ports
installed ports 0.1.0
added ports 0.1.0
```
<!-- run: cd ../ports && XDG_CACHE_HOME=$mine -->

**Help others find it:** give the repository the topic `cstar-package` on GitHub
(the gear next to *About*). It is then listed at
[github.com/topics/cstar-package](https://github.com/topics/cstar-package).

## Publish the next version

Raise `version` in `cstar.toml`, here to `"0.2.0"`. Then commit, tag, try and push:

<!-- run: sed -i 's/"0.1.0"/"0.2.0"/' cstar.toml -->
```console
$ git commit -a -m "Version 0.2.0"
$ git tag v0.2.0
$ cd ../try
$ cstar add ports
installed ports 0.2.0
ports 0.1.0 -> 0.2.0
$ cstar run test_ports.cst
ok
$ cd ../ports
$ git push origin main v0.2.0
```

`git commit -a` leaves out new files; add those with `git add` first.

**Which number to raise** depends on what the change means for programs that use
the package:

| Change | After `0.1.3` | After `1.4.2` |
|---|---|---|
| they must be changed: something was removed or renamed, takes other arguments or gives other results | `0.2.0` | `2.0.0` |
| they work as before, and there is something new | `0.1.4` | `1.5.0` |
| they work as before, and a mistake is gone | `0.1.4` | `1.4.3` |

cstar relies on this: a program that asks for 0.1.3 can be given 0.1.4, but not
0.2.0 ([which version you get](packages.md#packages-from-git)).

**Never move or delete a tag that you have pushed.** Some projects have its commit
in their `cstar.lock`, and new users would get other files under the same number.
Publish the next version instead. If the newest one is broken, do that soon,
because it is the one that `cstar add` takes.

## When the trial finds a mistake

| cstar says | What to do |
|---|---|
| `the tag 'v0.2.0' of package 'ports' has version '0.1.0' in its cstar.toml` | raise `version` |
| `a package from git can't have 'path' dependencies` | publish that package too, and use its URL |
| `package 'ports' contains a link: …`, or a submodule | put the files themselves there |
| `package 'ports' has a file name that does not work on every system: …` | rename the file |
| `cannot find module …` or `cannot find header …` | the file was never committed: `git add` it |

A tag that you have **not** pushed can be moved. Commit the repair, move the tag,
and delete the `cstar.lock` of the trial, which still names the old commit:

<!-- run: sed -i 's/"0.2.0"/"0.3.0"/' cstar.toml && git commit -aqm 0.3.0 && git tag v0.3.0 && (cd ../try && cstar add ports) -->
<!-- run: sed -i 's/"hello, "/"hi, "/' __init__.cst && git commit -aqm repaired -->
```console
$ git tag -f v0.3.0
$ rm ../try/cstar.lock
```
<!-- run: cd ../try && cstar add ports && printf 'import ports\nprint(ports.hello("you"))\n' >index.cst && test "$(cstar run)" = "hi, you" -->

Then try it again with `cstar add ports`.

## Good to know

- **A package can use packages.** Run `cstar add <url>` in its folder and commit
  `cstar.toml` and `cstar.lock`. The lock file is for your own tests; the projects
  of your users have their own.
- **C code** in [`cfunc` functions](native-interop.md) and in headers next to them
  is compiled into each program. Prefer that to a ready-made library
  (`extern "./x.so"`): a library runs on one system only, nobody can read what
  it does, and a program made by `cstar build` still needs the file in cstar's
  cache.
- **Private repositories** work the same way for everybody who can `git clone`
  them, also with a URL such as `git@github.com:you/ports.git`.
- **In the README,** say what the package does, and show the `cstar add` line and a
  short program that uses it. Add a license: without one, others have no right
  to use your code.

The exact rules for versions, files and sizes are in SPEC
[§16.5](../../SPEC.md#165-versions-normative) and
[§16.7](../../SPEC.md#167-installed-packages-normative).

Next: [packages](packages.md) and the [CLI reference](cli.md).
