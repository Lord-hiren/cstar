# Editor extension (VSCode)

`editors/vscode/` is a dependency-free VSCode extension for cstar source files
(`.cst`). Users read its
[own README](../../editors/vscode/README.md) (features, settings, install).
This page is for people changing it.

## What it provides

Syntax highlighting (TextMate grammar), completion and hover (driven by tables in
the extension source), snippets, live diagnostics from `cstar check`, a Run
button, comment toggling, auto-indent and auto-pairing. It never compiles or
executes code except through the explicit **Run** command.

## Layout

| File | Role | Size |
|---|---|---|
| `package.json` | manifest: id `cstar-lang.cstar-lang`, language id `cstar` for `.cst`, the `cstar.run` command and menus, settings (`cstar.executable`, `cstar.diagnostics`, `cstar.diagnosticsDelay`), editor defaults for `[cstar]` (4-space indent, tab completion) | version `0.3.0` |
| `src/extension.js` | activation, completion, hover, diagnostics runner, Run terminal, comment toggle | ~1,500 lines |
| `src/shell.js` | the Run command for the terminal's shell (PowerShell, cmd, POSIX); no `vscode` dependency | ~50 lines |
| `src/cli.js` | where the CLI is looked for, per OS (the Windows setup's folder from the registry); no `vscode` dependency | ~90 lines |
| `syntaxes/cstar.tmLanguage.json` | the TextMate grammar (`source.cstar`; every scope ends in `.cstar`) | ~200 lines |
| `snippets/cstar.json` | snippets | 30 prefixes |
| `language-configuration.json` | comments, brackets, auto-closing pairs, indentation rules | — |
| `test/smoke.js` | the smoke test | ~2,230 lines, 1363 checks |

### The tables inside `src/extension.js`

Completion and hover read from a handful of constant tables. When the language
changes, these are the places that must follow:

| Table | Holds |
|---|---|
| `RESERVED` | the reserved builtin names (completion suppresses them as new identifiers) |
| `KEYWORD_DOCS` | keyword hover/completion text |
| `EXCEPTION_DOCS` | the exception classes |
| `VARQUAL_QUALIFIER_DOCS` | the `variable.` qualifiers |
| `BUILTIN_DOCS` | one entry per builtin: signature and contract text |
| `METHOD_DOCS` | per-type method documentation shown after a `.` |
| `LEGACY_HOVER_DOCS` | hover text for `print`/`range` and constants |

`RESERVED` must contain every builtin name the compiler reserves (78: the names
in `is_reserved()` in `src/semantic.cpp` plus the tables in `src/builtins.h`).
The two shadowable builtins `args` and `env` (SPEC §3.5, §5.11.10;
`is_shadowable_builtin_name()` in `src/builtins.h`) are builtins but not
reserved: they have `BUILTIN_DOCS` entries and are listed in
`SHADOWABLE_BUILTINS`, never in `RESERVED`, so a `*args` parameter or an
`env = …` variable stays an ordinary name; their hover appears only in call
position.

The native interop words `cfunc` and `cinclude` (SPEC §4.5, §15.3) are
contextual, like `variable`: they are never in `RESERVED`. Their docs live in
`NATIVE_DOCS`, their hover appears only in the declaration shape
(`NATIVE_DECL_RE`), and the grammar's `cfunc-block` rule highlights the header
as cstar and the C body as `source.c`. `functionDeclarations()` records a
`cfunc` header as a function and skips its C body.

## Keeping it in sync with the language

For each language change, check the matching extension surface:

| Change | Update |
|---|---|
| new keyword | grammar keyword scopes, `KEYWORD_DOCS`, `RESERVED` if applicable, `language-configuration.json` indentation rules (if it opens a block), a snippet |
| declaration or call syntax change | grammar scopes, `functionDeclarations()` (the line scanner behind hover and identifier/`variable.` completions), completion snippets and hover examples |
| new builtin | `BUILTIN_DOCS` (signature + contract + SPEC pointer), `RESERVED` (or `SHADOWABLE_BUILTINS` for a shadowable one), the grammar's builtin-call scope, optionally a snippet |
| new method on a builtin type | `METHOD_DOCS` |
| new exception class | `EXCEPTION_DOCS`, grammar |
| renamed or moved documentation | the doc paths cited in hover text and snippet descriptions |

The smoke test asserts on these lists, so a forgotten update usually fails a
check rather than going unnoticed.

## Settings

Settings are read through one helper, `setting(key, default)`, which reads the
`cstar.*` section. The commands are `cstar.run` and `cstar.toggleLineComment`.
The pre-rename names (the `pentest.*` settings and command ids, the `.pen` /
`.pent` associations, the `pentest` CLI fallback and `PENTEST_PATH`) were
removed in cstar 0.4; the smoke test checks that they stay gone.

## How diagnostics work

The extension runs `cstar check <file>` when a document is opened, after edits
(debounced by `cstar.diagnosticsDelay`, default 400 ms), and immediately on
save, then parses stderr lines of the form `file:line:col: error: message` into
VSCode diagnostics. The check runs on a temporary `cstar-check-….cst` copy, with
the file's folder added to `CSTAR_PATH` so its imports still resolve. Entries
are joined with `path.delimiter`: `;` on Windows, `:` elsewhere (SPEC §14.2).

The CLI is located by `src/cli.js`. If `cstar.executable` is a path (absolute,
or containing `/` or `\`) it is used as-is. Otherwise the candidates are tried
in order:

- the bare name on `PATH`;
- on Windows, for the default name `cstar`: `<InstallDir>\bin\cstar.exe`, where
  `InstallDir` is what the setup wrote to `HKCU\Software\cstar` (read once with
  `reg export` into a UTF-16 temp file, because `reg query` prints in the OEM
  code page and loses a non-ASCII folder name; a failure just skips it), then the setup's default folder
  `%LOCALAPPDATA%\Programs\cstar\bin\cstar.exe`. A VS Code started before the
  install has the old `PATH`, so these find it anyway;
- on Linux: `~/.local/bin/<name>` and a **hard-coded**
  `~/Projects/Pentest/build/<name>` (a developer-machine convenience; clone
  elsewhere and set `cstar.executable`, or symlink into `~/.local/bin`).

If none works the user is warned once and highlighting, snippets and completion
keep working.

## How Run works

The ▶ button, the context menu and the palette command save the file first, then
send `cstar run <file>` to a reusable **cstar** terminal (a real terminal, so
`input()` prompts work). The file run is the one the button was clicked for, not
merely the active editor.

The command is typed into that terminal, so it must be quoted for its shell.
`src/shell.js` reads the shell from `vscode.env.shell` (the shell VS Code starts
new terminals with) and writes:

| Shell | Command |
|---|---|
| PowerShell 7, Windows PowerShell 5.1 | `& 'C:\…\cstar.exe' run 'C:\…\it''s.cst'` (call operator; `'` doubled) |
| Command Prompt | `"C:\…\cstar.exe" run "C:\…\x.cst"` |
| bash, zsh, sh, fish, Git Bash | `"cstar" run "/…/x.cst"`, with `\`, `$`, `` ` `` and `"` escaped |
| unknown | PowerShell on Windows (VS Code's default), POSIX elsewhere |

CI's `windows-test` job runs those commands in the real shells
(`tests/editor/test_run_command_windows.ps1`, through `test/run_command.js`) on
a folder named `it's a test & co`.

## Testing

```bash
node editors/vscode/test/smoke.js      # also: cd editors/vscode && npm test
```

No network and no dependencies: it loads the grammar, snippets and manifest,
tokenises sample lines using the grammar's real regular expressions, and drives
the completion and hover providers against a stubbed `vscode` API. Exit code `0`
means every check passed (currently 1363).

## Installing a development copy

```bash
./install-vscode-extension.sh          # from the repo root
# then: Ctrl+Shift+P → "Developer: Reload Window"
```

The script links `editors/vscode` into the extensions folder as
`cstar-lang.cstar-lang` (a directory junction on Windows, because Git Bash's
`ln -s` would silently copy). It first removes any other link in that folder
that resolves to this `editors/vscode`, such as the pre-rename
`pentest-lang.pentest-lang`, and only reports (never deletes) real folders with
a legacy name. To uninstall, delete the `cstar-lang.cstar-lang` link.
