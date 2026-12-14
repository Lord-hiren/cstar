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

// The folder the Windows setup recorded (HKCU\Software\cstar, InstallDir), or
// null. Read once per session; any failure counts as "not recorded".
let installDirCache;
function readInstallDirFromRegistry() {
  if (installDirCache !== undefined) return installDirCache;
  installDirCache = null;
  try {
    const out = execFileSync(
      'reg',
      ['query', 'HKCU\\Software\\cstar', '/v', 'InstallDir'],
      { encoding: 'utf8', timeout: 2000, windowsHide: true, stdio: ['ignore', 'pipe', 'ignore'] }
    );
    const m = /InstallDir\s+REG_(?:EXPAND_)?SZ\s+(.+?)\s*$/m.exec(out);
    if (m) installDirCache = m[1];
  } catch (e) {
    installDirCache = null;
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

module.exports = { isExplicitPath, cliLocations, readInstallDirFromRegistry };
