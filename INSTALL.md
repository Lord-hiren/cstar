# Installing cstar

How to install cstar `0.4.0` on Windows and Linux.

| Platform | How |
|---|---|
| **Windows** 10/11 x64 | the [setup program](#windows-setup-program) (recommended), [winget](#windows-winget) once cstar is accepted there, or the [zip](#windows-zip-no-install). Nothing else to install: cstar brings its own C compiler |
| **Linux** x86_64, Ubuntu or Debian | the [`.deb` package](#linux-deb-package) |
| **Linux** x86_64, other distributions | the [`.tar.gz`](#linux-targz) with its install script |
| Any (for development) | [build from source](#building-from-source) |
| macOS | not supported |

> **cstar 0.4.0 is the first release that runs natively on Windows.** Its
> Windows files are **not signed** yet, so Windows warns before running the
> setup program ([see below](#windows-setup-program)). Signing through
> SignPath Foundation is prepared ([code signing policy](README.md#code-signing-policy));
> releases after it is set up will be signed.

## The files

| File | For |
|---|---|
| `cstar-0.4.0-windows-x64-setup.exe` | Windows: installs cstar for your account |
| `cstar-0.4.0-windows-x64.zip` | Windows: the same files, without installing |
| `cstar_0.4.0_amd64.deb` | Ubuntu 22.04+, Debian 12+ |
| `cstar-0.4.0-linux-x86_64.tar.gz` | other x86-64 Linux with glibc 2.34 or newer |
| `SHA256SUMS` | the checksums of the four files |
| `cstar-0.4.0-winget-manifests.zip` | the winget manifests (for winget maintainers; not needed to install) |

Get them from the [cstar 0.4.0 release](https://github.com/Lord-hiren/cstar/releases/tag/v0.4.0)
on GitHub. Every file there was built by the project's CI from the tagged
source and install-tested on clean Windows and Linux systems before it was
published.

**Check your download.** Its SHA-256 checksum must equal the line for it in
`SHA256SUMS`. On Windows (PowerShell), compare the printed hash by eye:

```powershell
Get-FileHash cstar-0.4.0-windows-x64-setup.exe
Get-Content SHA256SUMS
```

On Linux, with `SHA256SUMS` in the same folder as the download:

```bash
sha256sum -c --ignore-missing SHA256SUMS   # prints "<file>: OK"
```

---

## Windows: setup program

1. **Run `cstar-0.4.0-windows-x64-setup.exe`.**
   - If Windows shows **"Windows protected your PC"**, click **More info**,
     then **Run anyway**. cstar 0.4.0 is not signed, so SmartScreen does not
     know its publisher. Check the download first (above).
   - No administrator rights are needed. cstar is installed for your account
     only, by default in `%LOCALAPPDATA%\Programs\cstar`.
   - Keep **Add cstar to PATH** ticked, so you can type `cstar` in any terminal.
2. **Open a new terminal** (Command Prompt or PowerShell). A terminal that was
   already open does not see the new PATH. Check:

   ```bat
   cstar --version
   ```

   It prints `cstar 0.4.0`.
3. **Run your first program.** Create `hello.cst` in an editor (VS Code,
   Notepad), or from the terminal:

   ```bat
   echo print("Hello, cstar!")> hello.cst
   ```

   (In PowerShell: `Set-Content hello.cst 'print("Hello, cstar!")'`.)

   ```bat
   cstar run hello.cst
   cstar build hello.cst
   hello.exe
   ```

   `run` compiles, caches and runs the program (`Hello, cstar!`); `build`
   writes `hello.exe`, a standalone program.

The first program takes a second or two, because cstar compiles its runtime for
your CPU once. After that a new program takes a fraction of a second, and one
you ran before starts at once. Compiled programs are cached in
`%LOCALAPPDATA%\cstar`.

> **Save `.cst` files as UTF-8.** Editors such as VS Code and Notepad do this by
> default, and so do `Set-Content` and Command Prompt's `echo`. Windows
> PowerShell 5.1's `>` and `Out-File` write UTF-16 instead, which cstar refuses
> with `error: source file is UTF-16; save it as UTF-8`. A UTF-8 byte-order mark
> (`Out-File -Encoding utf8`) is fine. In `0.4.0-preview.1` the mark was not
> accepted yet: both kinds of file stopped with `error: unexpected character`
> at line 1, column 1.

**Uninstalling:** Settings → Apps → Installed apps → **cstar** → Uninstall. This
removes the program folder, the PATH entry the setup added and the program
cache. Your `.cst` files are not touched. For a silent install or uninstall:
`setup.exe /S`, and `"%LOCALAPPDATA%\Programs\cstar\uninstall.exe" /S`.

**Updating:** run the newer setup program; there is no need to uninstall first.
It replaces the old version in place, with no file of it left behind, or
removes it first if it was installed in another folder. Close programs that use
cstar first: while `cstar.exe` or its compiler is running, the setup asks you
to close them and retry (a silent install exits with code 3 instead).

## Windows: winget

cstar's winget package is `cstar.cstar`. It installs the same setup program,
for your account only:

```bat
winget install cstar.cstar
winget upgrade cstar.cstar
winget uninstall cstar.cstar
```

winget lists a package only after it has been accepted into
[winget-pkgs](https://github.com/microsoft/winget-pkgs). If `winget install`
says no package was found, use the setup program above.

## Windows: zip (no install)

Unzip `cstar-0.4.0-windows-x64.zip` anywhere and run
`bin\cstar.exe` from the unzipped folder:

```bat
cstar-0.4.0-windows-x64\bin\cstar.exe run hello.cst
```

To type just `cstar`, add that `bin` folder to your PATH yourself. The folder
needs nothing else: `bin\cstar.exe` uses the C compiler in `toolchain\` next to
it. To remove it, delete the folder, and `%LOCALAPPDATA%\cstar` (the program
cache).

---

## Linux: .deb package

For Ubuntu 22.04 or newer and Debian 12 or newer, on x86-64:

```bash
sudo apt install ./cstar_0.4.0_amd64.deb
cstar --version          # cstar 0.4.0
```

The `./` matters: it tells apt to install the file instead of looking for a
package by that name. apt also installs what cstar needs to compile programs:
`clang` and the libcurl headers (`libcurl4-openssl-dev`).

```bash
echo 'print("Hello, cstar!")' > hello.cst
cstar run hello.cst      # compiles, caches and runs: Hello, cstar!
cstar build hello.cst    # writes ./hello
./hello
```

**Updating:** `sudo apt install ./<newer>.deb` installs it over the old version;
no need to remove it first.

**Uninstalling:** `sudo apt remove cstar`. The program cache stays in
`~/.cache/cstar` until you delete it.

## Linux: .tar.gz

For any x86-64 Linux with glibc 2.34 or newer (check with `ldd --version`).
First install cstar's two requirements: clang, and the libcurl headers.

| Distribution | Command |
|---|---|
| Ubuntu, Debian | `sudo apt-get install clang libcurl4-openssl-dev` |
| Fedora | `sudo dnf install clang libcurl-devel` |
| Arch | `sudo pacman -S clang curl` |
| openSUSE | `sudo zypper install clang libcurl-devel` |

Then:

```bash
tar -xzf cstar-0.4.0-linux-x86_64.tar.gz
cd cstar-0.4.0-linux-x86_64
./install.sh                     # into ~/.local/bin (no sudo)
```

`sudo ./install.sh --prefix /usr/local` installs it for every user instead. If
`~/.local/bin` is not on your PATH, `install.sh` says so and shows the line to
add. You can also run `bin/cstar` from the unpacked folder without installing.

**Updating:** run the newer tarball's `./install.sh`, with the same `--prefix`
if you gave one. It replaces `bin/cstar`.

**Uninstalling:** `./install.sh --uninstall`, with the same `--prefix` if you
gave one. Delete `~/.cache/cstar` too if you like (the program cache).

---

## Building from source

This is for working on cstar itself. On Linux (checked on Ubuntu 24.04):

```bash
sudo apt-get install -y build-essential clang make libcurl4-openssl-dev git python3
git clone https://github.com/Lord-hiren/cstar.git
cd cstar
make
build/cstar --version
make test                 # 403 checks, about a minute
```

| Tool | Why |
|---|---|
| `clang` (14 or newer) | compiles cstar itself, and every cstar program you run or build. Keep it on your `PATH` |
| `make`, `build-essential` | builds the toolchain |
| `libcurl4-openssl-dev` | the HTTP builtins (`http_get`, `http_post`); every program links libcurl |
| `git`, `python3` | gets the source; `make test` uses python3 for its local HTTP server |

`build/cstar` is self-contained: the runtime is embedded in it. To use it as
`cstar`, link it into a folder on your PATH:
`ln -sf "$PWD/build/cstar" ~/.local/bin/cstar`.

The Windows `cstar.exe`, its SDK folder and every package above are
cross-built on Linux or in WSL:
see [building and testing](docs/development/building-and-testing.md#building-cstarexe-for-windows).

> **Keep LF line endings.** The repository's `.gitattributes` keeps every file
> LF, on Windows too. Converting files to CRLF breaks the test suite.

---

## The VS Code extension (optional)

The extension provides:
- syntax highlighting, completion, hover help and snippets;
- live error squiggles and a ▶ Run button.

Install it from the repository folder, in a Linux terminal or in Git Bash on
Windows:

```bash
./install-vscode-extension.sh
```

Then, in VS Code, run **Developer: Reload Window** (Ctrl+Shift+P).

- **Linux:** everything works once `cstar` is on your `PATH`. Otherwise set the
  `cstar.executable` setting to the full path of `cstar`.
- **Windows:** with cstar installed by the setup program (and VS Code started
  or before it), highlighting, completion, hover, snippets, the error squiggles
  and the ▶ Run button work with no settings: the extension finds cstar in the
  folder the setup installed into, and Run works in PowerShell (the default
  terminal), Command Prompt and Git Bash.

## Troubleshooting

| Problem | Fix |
|---|---|
| "Windows protected your PC" when starting the setup | Click **More info** → **Run anyway**. cstar 0.4.0 is not signed yet; check the download against `SHA256SUMS` first |
| `'cstar' is not recognized` (Windows) | Open a **new** terminal after installing. Or run `%LOCALAPPDATA%\Programs\cstar\bin\cstar.exe` directly |
| `error: source file is UTF-16; save it as UTF-8` | The file was written by PowerShell's `>` or `Out-File`. Save it as UTF-8 (see [above](#windows-setup-program)) |
| `error: unexpected character` at line 1, column 1, in `0.4.0-preview.1` | The file is UTF-16 or starts with a byte-order mark. Save it as UTF-8 without one |
| `'clang' was not found on PATH` (Linux) | Install `clang`. It is needed every time a program is compiled, not only to build cstar |
| `curl/curl.h: No such file or directory` (Linux) | Install the libcurl development headers (`libcurl4-openssl-dev` on Ubuntu) |
| `version 'GLIBC_2.xx' not found` (Linux) | Your system is older than the packages support (glibc 2.34). [Build from source](#building-from-source) instead |
| `cstar: command not found` (Linux) | Make sure the folder `cstar` went into is on your PATH, and open a new terminal |
| Every run recompiles | The cache folder (`%LOCALAPPDATA%\cstar` on Windows, `~/.cache/cstar` on Linux, or `$XDG_CACHE_HOME/cstar`) cannot be created or is not writable |

## Next steps

- [Getting started](docs/guide/getting-started.md): your first programs and where files go
- [Language tour](docs/guide/language-tour.md): the whole language, with runnable examples
- [CLI reference](docs/guide/cli.md): every `cstar` command and option
