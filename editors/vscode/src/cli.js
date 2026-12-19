'use strict';

// cli.js — where the extension looks for the cstar CLI. No `vscode`
// dependency; everything that differs per machine (platform, environment,
// home folder, the registry) can be passed in, so the smoke test covers
// Windows on Linux.

const path = require('path');
const os = require('os');
const { execFileSync } = require('child_process');

// A `cstar.executable` value that names a file rather than a command: an
// absolute path, or one containing a `/` or `\`. It is used as-is.
function isExplicitPath(exe) {
  const s = String(exe || '');
  return path.isAbsolute(s) || path.win32.isAbsolute(s) || /[\\/]/.test(s);
}

// The InstallDir value of the [HKEY_CURRENT_USER\Software\cstar] section in
// the text of a `reg export` file, or null. A string value is written as
// "InstallDir"="C:\\Users\\..." with `\` and `"` escaped by a backslash.
function parseInstallDirExport(text) {
  let inKey = false;
  for (const raw of String(text || '').replace(/^\uFEFF/, '').split(/\r?\n/)) {
    const line = raw.trim();
    if (line.startsWith('[')) {
      inKey = line.toLowerCase() === '[hkey_current_user\\software\\cstar]';
      continue;
    }
    if (!inKey) continue;
    const m = /^"InstallDir"="((?:[^"\\]|\\.)*)"$/i.exec(line);
    if (m) return m[1].replace(/\\(.)/g, '$1') || null;
  }
  return null;
}

// The folder the Windows setup recorded (HKCU\Software\cstar, InstallDir), or
// null. Read once per session; any failure counts as "not recorded".
// `reg query` is not used: it prints in the console's OEM code page, which
// turns a non-ASCII folder name (C:\Users\José\...) into replacement
// characters; `reg export` writes a UTF-16 file.
let installDirCache;
function readInstallDirFromRegistry() {
  if (installDirCache !== undefined) return installDirCache;
  installDirCache = null;
  const fs = require('fs');
  const file = path.join(os.tmpdir(), `cstar-reg-${process.pid}-${Date.now()}.reg`);
  try {
    execFileSync(
      'reg',
      ['export', 'HKCU\\Software\\cstar', file, '/y'],
      { timeout: 2000, windowsHide: true, stdio: 'ignore' }
    );
    installDirCache = parseInstallDirExport(fs.readFileSync(file, 'utf16le'));
  } catch (e) {
    installDirCache = null;
  }
  try {
    fs.unlinkSync(file);
  } catch (e) {
    // nothing was written
  }
  return installDirCache;
}

// Candidates for a CLI name, tried in order:
//   - the name itself (the PATH of VS Code's environment);
//   - Linux/macOS: ~/.local/bin/<name> and the developer checkout's build
//     folder;
//   - Windows, for the default name `cstar`: <InstallDir>\bin\cstar.exe from
//     the registry, then %LOCALAPPDATA%\Programs\cstar\bin\cstar.exe (the
//     setup's default), so a VS Code started before the install, whose PATH
//     has no cstar yet, still finds it.
function cliLocations(name, opts) {
  const o = opts || {};
  const platform = o.platform || process.platform;
  const env = o.env || process.env;
  const home = o.homedir || os.homedir();
  if (platform !== 'win32') {
    return [
      name,
      path.posix.join(home, '.local', 'bin', name),
      path.posix.join(home, 'Projects', 'Pentest', 'build', name),
    ];
  }
  const list = [name];
  if (name === 'cstar') {
    const readInstallDir = o.readInstallDir || readInstallDirFromRegistry;
    let dir = null;
    try {
      dir = readInstallDir();
    } catch (e) {
      dir = null;
    }
    if (dir) list.push(path.win32.join(dir, 'bin', 'cstar.exe'));
    const local = env.LOCALAPPDATA || path.win32.join(home, 'AppData', 'Local');
    list.push(path.win32.join(local, 'Programs', 'cstar', 'bin', 'cstar.exe'));
  }
  const seen = new Set();
  return list.filter((c) => {
    const k = c.toLowerCase();
    if (seen.has(k)) return false;
    seen.add(k);
    return true;
  });
}

module.exports = { isExplicitPath, cliLocations, readInstallDirFromRegistry, parseInstallDirExport };
