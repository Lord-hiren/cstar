'use strict';

// shell.js — the ▶ Run command, written for the shell of the terminal it is
// typed into. No `vscode` dependency, so the smoke test (and the Windows CI
// check, test/run_command.js) can call it directly.
//
//   pwsh   PowerShell 7 or Windows PowerShell 5.1: a quoted program name
//          needs the call operator `&`; single quotes keep `$`, `` ` `` and
//          `&` literal, and a `'` is written twice.
//   cmd    Command Prompt: double quotes; backslashes stay as they are (a
//          Windows path cannot contain `"`).
//   posix  bash, zsh, sh, fish, Git Bash: double quotes with `\`, `$`, `` ` ``
//          and `"` escaped (the command Linux has always used).

// The kind of shell at `shellPath` (VS Code's vscode.env.shell). An empty or
// unknown shell is PowerShell on Windows (VS Code's default there) and POSIX
// elsewhere.
function shellKind(shellPath, platform) {
  const base = String(shellPath || '')
    .split(/[\\/]/)
    .pop()
    .toLowerCase()
    .replace(/\.exe$/, '');
  if (base === 'pwsh' || base === 'powershell' || base === 'pwsh-preview') return 'pwsh';
  if (base === 'cmd') return 'cmd';
  if (/^(bash|zsh|sh|dash|ksh|fish|tcsh|csh)$/.test(base)) return 'posix';
  return platform === 'win32' ? 'pwsh' : 'posix';
}

function quote(kind, s) {
  s = String(s);
  if (kind === 'pwsh') return "'" + s.replace(/'/g, "''") + "'";
  if (kind === 'cmd') return '"' + s + '"';
  return '"' + s.replace(/([\\$"`])/g, '\\$1') + '"';
}

// `<cli> run <file>` for a shell of the given kind.
function runCommand(kind, cli, file) {
  const cmd = quote(kind, cli) + ' run ' + quote(kind, file);
  return kind === 'pwsh' ? '& ' + cmd : cmd;
}

module.exports = { shellKind, runCommand, quote };
